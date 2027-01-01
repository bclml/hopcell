// The radio that a person carries, without its app or buttons (those are in handset.cpp): joining a
// tower, sending and receiving messages, and what it asks of its tower.
#include <cctype>
#include "node_util.h"

namespace hopcell {

RadioNode::RadioNode(Storage& s, const HardwareId& hw, const canada::CertifiedRadio& r, Peer everyone, Send send, Print print)
    : Node(s, hw, r, std::move(send), std::move(print)), everyone_(std::move(everyone)) {}

bool RadioNode::start() {
  if (!Node::start()) return false;
  radio_.key = key_;
  radio_.hardware = hardware_;
  if (owner_) radio_.owner = *owner_;
  if (!start_pact()) print_("The saved joined networks were damaged. A tower will tell this radio again.");
  if (!load_owner_key()) print_("The saved network key is damaged. Restore it from its backup.");
  watch_votes();
  if (auto n = storage_.get("name")) radio_.name.assign(n->begin(), n->end());
  speed_.send = [this](const Peer& to, const Bytes& b) {
    if (!link_ || to != tower_) return;
    Bytes p{uint8_t(Inside::speed)};
    p.insert(p.end(), b.begin(), b.end());
    send_inside(p);
  };
  speed_.allowed = [this] { return !emergency_open(); };
  // A damaged network key isn't dangerous: the radio just asks again.
  if (auto c = storage_.get("pass")) radio_.credential = Credential::decode(*c);
  if (auto g = storage_.get("groups")) {
    Reader r(*g);
    while (r.ok() && !r.done()) {
      Group x;
      x.key = r.arr<32>();
      x.name = r.text(Group::max_name);
      if (r.ok() && groups_.size() < max_groups) groups_.push_back(x);
    }
  }
  return true;
}

// --- Connecting ---

void RadioNode::stop(uint32_t wait) {
  join_.reset();
  link_.reset();
  here_.clear();
  next_ = seconds_ + wait;
}

void RadioNode::begin() {
  join_ = std::make_unique<RadioJoin>(radio_, nullptr, &pact_);
  tower_.clear();
  next_ = seconds_ + retry_every;
  send_(everyone_, packet(Packet::hello, join_->hello()));
}

void RadioNode::tick(uint32_t seconds) {
  seconds_ = seconds;
  updater_.tick(seconds);
  if (started_) pact_tick();
  if (!started_ || !may_transmit() || !owner_ || radio_.name.empty() || now() == 0) return;
  if (link_) {
    if (seconds_ - heard_ > silent_timeout) { print_("Tower lost. NO TOWER."); stop(0); }
    else if (seconds_ - last_check_ >= check_every) {
      last_check_ = seconds_;
      send_inside({});
    }
  }
  if (link_) ask_people();
  for (size_t i = 0; i < recordings_.size();) {
    Recording& r = recordings_[i];
    if (!link_) r.answered = r.moved = seconds_;
    const bool silent = seconds_ - r.answered > file_no_answer;
    if (r.kind != Kind::file || (!silent && seconds_ - r.moved <= file_stuck)) { i++; continue; }
    print_(silent ? "File not sent. The tower doesn't answer. It may need a firmware update." : "File not sent. The tower is full.");
    const MessageId id = r.id;
    drop(id);
    unconfirmed_.erase(std::remove_if(unconfirmed_.begin(), unconfirmed_.end(), [&](const Unconfirmed& u) { return u.id == id; }), unconfirmed_.end());
    tell(id, Progress::failed);
  }
  if (link_) send_waiting();
  while (!unconfirmed_.empty() && now() >= unconfirmed_.front().until) {
    print_("Not confirmed: your message to " + printable(unconfirmed_.front().name) + ".");
    tell(unconfirmed_.front().id, Progress::failed);
    unconfirmed_.pop_front();
  }
  for (auto a = arriving_.begin(); a != arriving_.end();) a = seconds_ - a->second.last > 3600 ? arriving_.erase(a) : std::next(a);
  if (next_alarm_ && seconds_ >= next_alarm_) {
    next_alarm_ = seconds_ + 10;
    const auto p = people_.find(alarm_);
    print_("*** EMERGENCY: " + (p == people_.end() ? "someone" : printable(p->second.pass.name)) + " needs help. Type: helping ***");
  }
  if (!link_ && seconds_ >= next_) begin();
}

Registration RadioNode::registration() const {
  if (link_) return Registration::connected;
  if (!may_transmit()) return Registration::label;
  if (!owner_) return Registration::no_network;
  if (radio_.name.empty()) return Registration::no_name;
  if (!now()) return Registration::no_time;
  // A tower's answer counts until it has had time to answer again.
  if (last_answer_ == Result::ok || seconds_ - answered_at_ > ask_again_every + 30) return Registration::no_tower;
  switch (last_answer_) {
    case Result::request_pending: return Registration::waiting_for_admin;
    case Result::banned: return Registration::banned;
    case Result::request_limit: case Result::store_full: return Registration::too_many_requests;
    case Result::expired: case Result::removed: case Result::issuer_removed: case Result::wrong_hardware: return Registration::asking_again;
    default: return Registration::refused;
  }
}
void RadioNode::receive(const Peer& from, const Bytes& p) {
  if (!started_ || p.empty()) return;
  const Bytes body(p.begin() + 1, p.end());
  switch (Packet(p[0])) {
    case Packet::reply: {
      if (!join_ || !tower_.empty()) return;
      // Someone else could answer first with rubbish. Keep the attempt alive for the real tower by
      // starting a fresh one straight away instead of waiting.
      Bytes proof;
      const Result r = join_->on_reply(body, now(), proof);
      if (r != Result::ok) { join_.reset(); next_ = seconds_ + 1; return; }
      tower_ = from;
      send_(tower_, packet(Packet::proof, proof));
      return;
    }
    case Packet::answer: {
      if (!join_ || from != tower_) return;
      const Result r = join_->on_answer(body, now());
      last_answer_ = r;
      answered_at_ = seconds_;
      if (r == Result::approved && join_->new_key()) {
        radio_.credential = join_->new_key();
        save("pass", radio_.credential->encode());
        print_("Approved. Connecting.");
        stop(0);
      } else if (r == Result::ok && join_->session()) {
        link_ = std::make_unique<Link>(*join_->session());
        join_.reset();
        heard_ = last_check_ = seconds_;
        print_("Connected to " + printable(link_->session().peer.pass.name) + ".");
        updater_.greet(tower_);
        Writer t;  // before any message: a tower that has just restarted needs it to judge their age
        t.u8(uint8_t(Inside::time));
        t.u32(now());
        send_inside(t.out);
        send_groups();
        papers_at_ = std::min(papers_at_, seconds_ + 1);
        next_people_ = seconds_;
        if (link_) ask_people();
        // Bans and removals travel between towers in people's pockets too.
        for (const Bytes& n : notices_) {
          if (!link_) break;
          Bytes b{uint8_t(Inside::notice)};
          b.insert(b.end(), n.begin(), n.end());
          send_inside(b);
        }
        if (link_) send_waiting();
      } else {
        if (r == Result::request_pending) print_("Waiting for an admin. Your code is " + request_code(key_.pub));
        else print_(std::string("Not connected: ") + name_of(r));
        // These can only be fixed with a new network key, so ask for one next time.
        if (r == Result::expired || r == Result::removed || r == Result::issuer_removed || r == Result::wrong_hardware) radio_.credential.reset();
        stop(r == Result::malformed ? retry_every : ask_again_every);
      }
      return;
    }
    case Packet::data: {
      if (!link_ || from != tower_) return;
      const auto plain = link_->unpack(p);
      if (!plain) return;
      heard_ = seconds_;
      if (!plain->empty()) on_inside(*plain);
      return;
    }
    default: return;
  }
}

void RadioNode::send_inside(const Bytes& plain) {
  const Bytes p = link_->pack(plain);
  if (p.empty()) stop(0);
  else send_(tower_, p);
}

void RadioNode::send_update(const Peer& to, const Bytes& plain) {
  if (to == "app") { if (on_app_update) on_app_update(plain); }
  else if (link_ && to == tower_) send_inside(plain);
}

// Now and then, in case an announcement was lost.
void RadioNode::ask_people() {
  if (seconds_ < next_people_) return;
  next_people_ = seconds_ + people_every;
  send_inside({uint8_t(Inside::people)});
}

void RadioNode::send_groups() {
  if (!link_) return;
  Writer w;
  w.u8(uint8_t(Inside::groups));
  for (const Group& g : groups_) w.arr(g.id());
  send_inside(w.out);
}

bool RadioNode::send_mesh(const Bytes& packet) {
  if (!link_ || packet.empty() || packet.size() > 255) return false;
  Bytes b{uint8_t(Inside::mesh)};
  b.insert(b.end(), packet.begin(), packet.end());
  send_inside(b);
  return link_ != nullptr;
}

bool RadioNode::send_home(uint8_t number, const Bytes& packet) {
  if (!link_ || packet.empty() || packet.size() > max_home) return false;
  Bytes b{uint8_t(Inside::home), number};
  b.insert(b.end(), packet.begin(), packet.end());
  send_inside(b);
  return link_ != nullptr;
}

bool RadioNode::send_box(const Id& to, const Bytes& body) {
  if (!link_ || body.empty() || body.size() > max_box) return false;
  Writer w;
  w.u8(uint8_t(Inside::box));
  w.u8(box_relays);
  Arr<8> tag;
  random_bytes(tag.data(), tag.size());
  w.arr(tag);
  w.arr(to);
  w.arr(permanent_id(key_.pub));
  w.raw(body);
  send_inside(w.out);
  return link_ != nullptr;
}

bool RadioNode::read_board() {
  if (!link_) return false;
  send_inside({uint8_t(Inside::board), 1});
  return true;
}
bool RadioNode::post_note(const std::string& text, uint8_t days) {
  if (!link_ || text.empty() || text.size() > TowerNode::max_note) return false;
  Writer w;
  w.u8(uint8_t(Inside::board));
  w.u8(2);
  w.u8(days);
  w.text(text);
  send_inside(w.out);
  return true;
}
bool RadioNode::remove_note(const Arr<4>& id) {
  if (!link_) return false;
  Writer w;
  w.u8(uint8_t(Inside::board));
  w.u8(3);
  w.arr(id);
  send_inside(w.out);
  return true;
}

bool RadioNode::send_map(const Bytes& step) {
  if (!link_ || step.empty() || (step[0] != uint8_t(MapStep::give) && step[0] != uint8_t(MapStep::ask))) return false;
  Writer w;
  w.u8(uint8_t(Inside::map));
  w.raw(step);
  send_inside(w.out);
  return true;
}

// --- Groups ---

const Group* RadioNode::group(const Id& id) const {
  for (const Group& g : groups_) if (g.id() == id) return &g;
  return nullptr;
}

bool RadioNode::save_groups() {
  Writer w;
  for (const Group& g : groups_) { w.arr(g.key); w.text(g.name); }
  return save("groups", w.out);
}

// These words are shown in front of messages, so a group can't be called that to fool people.
static bool looks_official(const std::string& name) {
  std::string s;
  for (char c : name) if (std::isalnum(static_cast<unsigned char>(c))) s += char(std::tolower(static_cast<unsigned char>(c)));
  return s.rfind("public", 0) == 0 || s.rfind("private", 0) == 0 || s.rfind("emergency", 0) == 0;
}
bool RadioNode::add_group(const Group& g) {
  if (looks_official(g.name)) return false;
  if (g.name.empty() || g.name.size() > Group::max_name || groups_.size() >= max_groups || group(g.id())) return false;
  groups_.push_back(g);
  if (!save_groups()) { groups_.pop_back(); return false; }
  send_groups();
  return true;
}

bool RadioNode::leave_group(const Id& id) {
  const auto g = std::find_if(groups_.begin(), groups_.end(), [&](const Group& x) { return x.id() == id; });
  if (g == groups_.end()) return false;
  groups_.erase(g);
  send_groups();
  return save_groups();
}

bool RadioNode::invite(const Id& person, const Group& g) {
  Writer w;
  w.arr(g.key);
  w.text(g.name);
  const auto e = make(Kind::group_key, person, w.out, Range::cluster, false);
  return e && queue(*e);
}

// --- Sending ---

std::string RadioNode::name_for(const Id& to) const {
  if (to == to_everyone) return "Public";
  if (const Group* g = group(to)) return g->name;
  const auto p = people_.find(to);
  return p == people_.end() ? "someone" : p->second.pass.name;
}

std::optional<Envelope> RadioNode::make(Kind kind, const Id& to, const Bytes& plain, Range range, bool emergency) {
  if (to == to_everyone) return to_all(kind, key_, plain, now(), range, emergency);
  if (const Group* g = group(to)) return to_group(kind, key_, *g, plain, now(), emergency);
  const auto p = people_.find(to);
  if (p == people_.end()) return std::nullopt;
  return to_person(kind, key_, p->second.pass.key, plain, now(), emergency);
}

// What goes first: emergencies, then text, then voice, then files.
static int rank(Kind k, bool emergency) { return emergency ? 0 : k == Kind::voice ? 2 : k == Kind::file ? 3 : 1; }

void RadioNode::line_up(const Envelope& e, const MessageId& part_of) {
  const int mine = rank(e.kind, e.emergency());
  const auto at = std::find_if(outgoing_.begin(), outgoing_.end(), [&](const Outgoing& o) { return rank(o.message.kind, o.message.emergency()) > mine; });
  outgoing_.insert(at, {e, seconds_, part_of});
}
void RadioNode::drop(const MessageId& recording) {
  outgoing_.erase(std::remove_if(outgoing_.begin(), outgoing_.end(), [&](const Outgoing& o) { return o.part_of == recording; }), outgoing_.end());
  recordings_.erase(std::remove_if(recordings_.begin(), recordings_.end(), [&](const Recording& r) { return r.id == recording; }), recordings_.end());
}

bool RadioNode::queue(const Envelope& e) {
  if (outgoing_.size() >= max_outgoing) return false;
  line_up(e, {});
  if (link_) send_waiting();
  return true;
}

void RadioNode::tell(const MessageId& id, Progress p) { if (on_progress) on_progress(id, p); }

std::optional<MessageId> RadioNode::send_text(const Id& to, const std::string& text, bool emergency) {
  if (!radio_.credential || text.size() > max_text) return std::nullopt;
  if (to == to_everyone && !link_) return std::nullopt;  // Public messages are not kept
  const auto e = make(Kind::text, to, Bytes(text.begin(), text.end()), Range::cluster, emergency);
  if (!e) return std::nullopt;
  const bool person = !e->is_public() && !e->to_group();
  if (person) {
    if (unconfirmed_.size() >= 64) unconfirmed_.pop_front();
    unconfirmed_.push_back({e->id, e->id, to, name_for(to), now() + 24 * 3600});
  }
  if (!queue(*e)) {
    if (person) unconfirmed_.pop_back();
    return std::nullopt;
  }
  return e->id;
}

std::optional<MessageId> RadioNode::send_voice(const Id& to, Codec codec, uint8_t seconds, const Bytes& sound, Range range, bool emergency) {
  if (!radio_.credential || !link_ || sound.empty() || sound.size() > VoicePiece::max_data * VoicePiece::max_pieces) return std::nullopt;
  if (to != to_everyone && !group(to) && !people_.count(to)) return std::nullopt;
  if (!emergency && seconds > pact_.limits().voice_seconds) return std::nullopt;
  if (std::count_if(recordings_.begin(), recordings_.end(), [](const Recording& r) { return r.kind == Kind::voice; }) >= long(max_recordings)) return std::nullopt;
  // One at a time for each person or channel.
  if (!emergency) for (const auto& r : recordings_) if (r.to == to && r.kind == Kind::voice) return std::nullopt;
  Recording r{{}, to, codec, seconds, sound, range, emergency};
  random_bytes(r.id.data(), r.id.size());
  const auto at = std::find_if(recordings_.begin(), recordings_.end(), [&](const Recording& x) { return rank(x.kind, x.emergency) > rank(Kind::voice, emergency); });
  recordings_.insert(at, r);
  if (people_.count(to)) unconfirmed_.push_back({r.id, {}, to, name_for(to), now() + 24 * 3600});
  send_waiting();
  return r.id;
}

std::optional<MessageId> RadioNode::send_file(const Id& to, const std::string& name, const Bytes& content) {
  if (!files_ok_ || !radio_.credential || !link_ || content.empty() || content.size() > std::min<size_t>(max_file, pact_.limits().file_kb * 1024u) || !SmallFile::good_name(name)) return std::nullopt;
  if (to == to_everyone || (!group(to) && !people_.count(to))) return std::nullopt;
  if (std::count_if(recordings_.begin(), recordings_.end(), [](const Recording& r) { return r.kind == Kind::file; }) >= long(max_files)) return std::nullopt;
  Recording r{{}, to, Codec::opus, 0, SmallFile{name, content}.encode(), Range::cluster, false, 0, Kind::file, seconds_, seconds_};
  random_bytes(r.id.data(), r.id.size());
  recordings_.push_back(r);
  if (people_.count(to)) unconfirmed_.push_back({r.id, {}, to, name_for(to), now() + 24 * 3600});
  send_waiting();
  return r.id;
}

void RadioNode::received(const Id& from, const MessageId& id) {
  if (const auto e = make(Kind::receipt, from, Receipt{id, false}.encode(), Range::cluster, false)) queue(*e);
}

bool RadioNode::send_live(const Id& to, const MessageId& talk, uint16_t number, Codec codec, const Bytes& sound) {
  if (!link_ || level() != Level::admin || sound.size() > LiveFrame::max_data) return false;
  const auto e = make(Kind::live, to, LiveFrame{talk, number, codec, sound}.encode(), Range::cluster, true);
  if (!e) return false;
  Bytes b{uint8_t(Inside::message)};
  const Bytes m = e->encode();
  b.insert(b.end(), m.begin(), m.end());
  send_inside(b);
  return true;
}

void RadioNode::played(const Id& from, const MessageId& recording) {
  if (const auto e = make(Kind::receipt, from, Receipt{recording, true}.encode(), Range::cluster, false)) queue(*e);
}

bool RadioNode::send_news(EmergencyStep step, const Id& person) {
  if (level() != Level::admin) return false;
  const auto e = make(Kind::emergency, to_everyone, EmergencyNews{step, person}.encode(), Range::cluster, true);
  return e && queue(*e);
}

std::string RadioNode::help_text(const std::string& name, const std::string& place) {
  return ("EMERGENCY. " + name + " needs help." + (place.empty() ? std::string(" ") + no_place + ". No GPS lock." : (place.rfind(no_place, 0) == 0 ? " " : " At ") + place)).substr(0, max_text);
}

size_t RadioNode::call_for_help(const std::string& place) {
  const std::string say = "EMERGENCY. " + radio_.name + " needs help.";
  size_t admins = 0;
  for (const auto& p : people_)
    if (p.second.pass.level == Level::admin && send_text(p.first, help_text(radio_.name, place), true)) admins++;
  send_text(to_everyone, say, true);  // without the place: anyone can read it
  return admins;
}

void RadioNode::send_waiting() {
  for (auto o = outgoing_.begin(); o != outgoing_.end();) {
    if (o->message.time_left(now())) { ++o; continue; }
    const MessageId whole = o->part_of;
    if (whole == MessageId{}) { o = outgoing_.erase(o); continue; }
    drop(whole);  // without one piece, the rest is no use
    tell(whole, Progress::failed);
    o = outgoing_.begin();
  }
  // Pieces of a recording or file are made a few at a time, so signing them doesn't hold up
  // everything else. Something less urgent never takes the place of something more urgent.
  for (;;) {
    const auto next = std::find_if(recordings_.begin(), recordings_.end(), [](const Recording& r) { return r.next * VoicePiece::max_data < r.sound.size(); });
    if (next == recordings_.end()) break;  // all made; the last ones are on their way
    Recording& r = *next;
    const int mine = rank(r.kind, r.emergency);
    if (std::count_if(outgoing_.begin(), outgoing_.end(), [&](const Outgoing& o) { return o.part_of != MessageId{} && rank(o.message.kind, o.message.emergency()) <= mine; }) >= 4) break;
    const size_t at = r.next * VoicePiece::max_data;
    const uint8_t index = uint8_t(r.next++), count = uint8_t((r.sound.size() + VoicePiece::max_data - 1) / VoicePiece::max_data);
    const Bytes data(r.sound.begin() + long(at), r.sound.begin() + long(std::min(r.sound.size(), at + VoicePiece::max_data)));
    const auto e = make(r.kind, r.to, r.kind == Kind::file ? FilePiece{r.id, index, count, data}.encode() : VoicePiece{r.id, index, count, r.codec, r.seconds, data}.encode(), r.range, r.emergency);
    if (!e) {
      const MessageId id = r.id;
      drop(id);
      tell(id, Progress::failed);
      break;
    }
    line_up(*e, r.id);
  }
  int sent = 0;
  for (auto& o : outgoing_) {
    if (++sent > 8 || !link_) return;
    if (seconds_ < o.next) continue;
    o.next = seconds_ + 3;
    Bytes b{uint8_t(Inside::message)};
    const Bytes m = o.message.encode();
    b.insert(b.end(), m.begin(), m.end());
    send_inside(b);
  }
}

void RadioNode::on_answer(const MessageId& id, Answer a) {
  static const char* const why[] = {"", "", "", "The tower doesn't know that person.", "You don't have permission for that.",
                                    "The tower is saving its battery.", "Someone else is talking.", "The message is too old. Check the time."};
  if (a == Answer::line_busy) { print_(why[int(a)]); return; }
  const auto o = std::find_if(outgoing_.begin(), outgoing_.end(), [&](const Outgoing& x) { return x.message.id == id; });
  if (o == outgoing_.end()) {
    if (a == Answer::no_permission) print_(std::string("Not sent. ") + why[int(a)]);  // live voice
    return;
  }
  const auto r = std::find_if(recordings_.begin(), recordings_.end(), [&](const Recording& x) { return x.id == o->part_of; });
  if (r != recordings_.end()) r->answered = seconds_;
  if (a == Answer::slow_down) {
    if (o->message.kind == Kind::text) print_("The tower is busy. Trying again in 15 seconds.");
    o->next = seconds_ + 15;
    return;
  }
  const bool good = a == Answer::sent || a == Answer::holding;
  const Outgoing done = *o;
  outgoing_.erase(o);
  if (done.part_of != MessageId{}) {
    if (r == recordings_.end()) return;
    r->moved = seconds_;
    const bool more = r->next * VoicePiece::max_data < r->sound.size() || std::any_of(outgoing_.begin(), outgoing_.end(), [&](const Outgoing& x) { return x.part_of == done.part_of; });
    if (good && more) { send_waiting(); return; }
    const std::string what = r->kind == Kind::file ? "File" : "Voice message", who = printable(name_for(r->to));
    drop(done.part_of);
    if (!good) unconfirmed_.erase(std::remove_if(unconfirmed_.begin(), unconfirmed_.end(), [&](const Unconfirmed& u) { return u.id == done.part_of; }), unconfirmed_.end());
    tell(done.part_of, !good ? Progress::failed : a == Answer::sent ? Progress::sent : Progress::held);
    print_(good ? what + " sent to " + who + "." : what + " not sent. " + why[int(a)]);
    if (link_) send_waiting();
    return;
  }
  const Kind kind = done.message.kind;
  if (kind == Kind::receipt) return;
  const auto u = std::find_if(unconfirmed_.begin(), unconfirmed_.end(), [&](const Unconfirmed& x) { return x.envelope == id; });
  tell(id, !good ? Progress::failed : a == Answer::sent ? Progress::sent : Progress::held);
  if (!good) {
    if (u != unconfirmed_.end()) unconfirmed_.erase(u);
    print_(std::string("Not sent. ") + why[int(a)]);
  } else if (done.message.is_public()) {
    print_(kind == Kind::text ? "Sent to everyone." : "Done.");
  } else if (u != unconfirmed_.end()) {
    print_(a == Answer::holding ? printable(u->name) + " is away. The tower will hold it for up to 24 hours." : "Sent to " + printable(u->name) + ".");
  } else {
    print_("Sent to " + printable(name_for(done.message.to)) + ".");
  }
}

// --- Receiving ---

void RadioNode::on_inside(const Bytes& plain) {
  Reader r(plain);
  switch (Inside(r.u8())) {
    case Inside::answer: {
      const MessageId id = r.arr<8>();
      const uint8_t a = r.u8();
      if (r.done() && a <= uint8_t(Answer::too_old)) on_answer(id, Answer(a));
      return;
    }
    case Inside::deliver: {
      const auto e = Envelope::decode(r.rest());
      if (!e) return;
      // Without the sender's key it can't be checked. Not confirming it means it will come again.
      if (!on_message(*e)) {
        Bytes b{uint8_t(Inside::who)};
        b.insert(b.end(), e->from.begin(), e->from.end());
        send_inside(b);
        return;
      }
      if (e->kind == Kind::live || !link_) return;
      Writer w;
      w.u8(uint8_t(Inside::received));
      w.arr(e->from);
      w.arr(e->id);
      send_inside(w.out);
      return;
    }
    case Inside::person: {
      const bool here = r.u8() == 1;
      const auto c = Credential::decode(r.blob(Credential::max_size));
      // The tower can't invent people: each key is signed by the owner or an admin.
      if (!r.done() || !c || c->pass.role != Role::client || c->pass.key == key_.pub || !trusted(*c)) return;
      if (on_key) on_key(*c);
      const Id id = c->pass.id();
      const bool known = people_.count(id);
      if (people_.size() >= max_people && !known) {
        // The owner's radio lists the admins, so each has to get in. They stay on the list after that, so somebody who
        // is away and already on it, or no admin, makes room.
        if (!issuer_ || !pact_.home(c->pass) || c->pass.level != Level::admin) return;
        std::set<Seat> listed;
        if (const Admins* a = pact_.admins(*owner_)) for (const auto& e : a->all) listed.insert(e.seat);
        const auto spare = std::find_if(people_.begin(), people_.end(), [&](const auto& p) {
          return !here_.count(p.first) && (p.second.pass.level != Level::admin || listed.count(seat_of(p.second.pass.key)));
        });
        if (spare == people_.end()) return;
        people_.erase(spare);
      }
      people_[id] = *c;
      if (here) here_[id] = true; else here_.erase(id);
      if (on_person) on_person(id);
      if (!known || seconds_ < show_people_until_) print_("  " + printable(c->pass.name) + "  " + request_code(c->pass.key) + (here ? "  here" : "  away"));
      return;
    }
    case Inside::notice: {
      const Bytes raw = r.rest();
      if (!Notice::decode(raw) || std::find(notices_.begin(), notices_.end(), raw) != notices_.end()) return;
      notices_.push_back(raw);
      if (notices_.size() > max_carried_notices) notices_.pop_front();
      return;
    }
    case Inside::power: {
      const int percent = r.u8();
      if (r.done()) print_("The tower's battery is at " + std::to_string(percent) + "%. It may switch off soon.");
      return;
    }
    case Inside::offer: case Inside::ask: case Inside::data:
      if (owner_) updater_.receive(*owner_, tower_, Step(plain[0]), r.rest());
      return;
    case Inside::mesh: if (on_mesh) on_mesh(r.rest()); return;
    case Inside::box: {
      r.u8();
      r.arr<8>();
      const Id to = r.arr<16>(), from = r.arr<16>(), me = permanent_id(key_.pub);
      const Bytes body = r.rest();
      if (r.ok() && !body.empty() && from != me && (to == me || to == to_everyone) && on_box) on_box(from, body);
      return;
    }
    case Inside::board: {
      const uint8_t what = r.u8();
      if (what == 4) {
        BoardNote n;
        n.id = r.arr<4>();
        n.at = r.u32();
        n.until = r.u32();
        n.mine = r.u8() != 0;
        n.name = printable(r.text(Pass::max_name));
        n.text = printable(r.text(TowerNode::max_note));
        if (r.done() && on_note) on_note(n);
      } else if (what == 5) {
        const uint8_t a = r.u8();
        if (r.done() && a <= uint8_t(BoardAnswer::bad) && on_board) on_board(BoardAnswer(a));
      }
      return;
    }
    case Inside::map: {
      const Bytes step = r.rest();
      if (!step.empty() && on_map) on_map(step);
      return;
    }
    case Inside::pact: on_pact(r); return;
    case Inside::home: {
      const uint8_t number = r.u8();
      const Bytes packet = r.rest();
      if (!packet.empty() && on_home) on_home(number, packet);
      return;
    }
    case Inside::neighbour: on_neighbours(r); return;
    case Inside::speed: speed_.receive(tower_, r.rest()); return;
    default: return;
  }
}

// False means the sender isn't known yet. Anything that fails a check is dropped, and true is
// returned so that it stops coming.
bool RadioNode::on_message(const Envelope& e) {
  if (e.from == permanent_id(key_.pub)) return true;
  const auto p = people_.find(e.from);
  if (p == people_.end() || !trusted(p->second)) return false;
  const Key key{e.from, e.id};
  if (std::find(recent_.begin(), recent_.end(), key) != recent_.end()) return true;
  const Pass from = p->second.pass;
  const Group* g = e.to_group() ? group(e.to) : nullptr;
  Opened m;
  if (open_message(e, key_, from, now(), m, g) != Read::ok) return true;
  first_time(recent_, key, 1024);

  Incoming i;
  i.kind = e.kind;
  i.id = e.id;
  i.from = from;
  i.to = e.to;
  i.where = e.is_public() ? "Public" : g ? g->name : "";
  i.emergency = e.emergency();
  i.hops = e.hops();
  i.sent = e.created;
  const bool person = !e.is_public() && !e.to_group();
  auto confirm = [&](const MessageId& id) {
    if (!person) return;
    if (const auto r = to_person(Kind::receipt, key_, from.key, Receipt{id, false}.encode(), now())) queue(*r);
  };
  switch (e.kind) {
    case Kind::text:
      i.text = m.text;
      show(i);
      confirm(e.id);
      return true;
    case Kind::voice: {
      const auto v = VoicePiece::decode(m.plain);
      if (!v) return true;
      auto whole = piece(e.from, v->recording, v->index, v->count, v->data, Kind::voice);
      if (!whole) return true;
      i.sound = std::move(*whole);
      i.id = v->recording;
      i.codec = v->codec;
      i.seconds = v->seconds;
      show(i);
      if (!hold_voice_) confirm(v->recording);
      return true;
    }
    case Kind::file: {
      const auto v = files_ok_ ? FilePiece::decode(m.plain) : std::nullopt;
      if (!v) return true;
      const auto whole = piece(e.from, v->file, v->index, v->count, v->data, Kind::file);
      if (!whole) return true;
      auto f = SmallFile::decode(*whole);
      if (!f) return true;
      i.id = v->file;
      i.text = f->name;
      i.sound = std::move(f->content);
      show(i);  // the sender is told once the phone has it: see received()
      return true;
    }
    case Kind::live: {
      const auto f = LiveFrame::decode(m.plain);
      if (!f || from.level != Level::admin) return true;
      i.id = f->talk;
      i.codec = f->codec;
      i.number = f->number;
      i.sound = f->data;
      if (f->number == 0) print_("LIVE: " + printable(from.name));
      if (on_incoming) on_incoming(i);
      return true;
    }
    case Kind::receipt: {
      const auto r = Receipt::decode(m.plain);
      if (!r) return true;
      const auto u = std::find_if(unconfirmed_.begin(), unconfirmed_.end(), [&](const Unconfirmed& x) { return x.id == r->of && x.to == e.from; });
      if (u != unconfirmed_.end()) {
        if (!r->played) print_("Delivered to " + printable(u->name) + ".");
        unconfirmed_.erase(u);
      }
      tell(r->of, r->played ? Progress::played : Progress::delivered);
      return true;
    }
    case Kind::emergency: {
      const auto n = EmergencyNews::decode(m.plain);
      if (!n || from.level != Level::admin) return true;
      i.news = *n;
      const bool me = n->person == permanent_id(key_.pub);
      if (n->step == EmergencyStep::answer) {
        print_(me ? "*** " + printable(from.name) + " is helping you. ***" : printable(from.name) + " is answering the emergency.");
        if (n->person == alarm_) next_alarm_ = 0;
      } else {
        print_(n->step == EmergencyStep::open ? "*** EMERGENCY opened by " + printable(from.name) + " ***" : "The emergency is over.");
        if (n->step == EmergencyStep::close) next_alarm_ = 0;
        emergency_until_ = n->step == EmergencyStep::open ? e.created + EmergencyNews::lasts_minutes * 60 : 0;
      }
      if (on_incoming) on_incoming(i);
      return true;
    }
    case Kind::group_key: {
      Reader r(m.plain);
      Group x;
      x.key = r.arr<32>();
      x.name = r.text(Group::max_name);
      if (!r.done()) return true;
      if (add_group(x)) {
        print_(printable(from.name) + " added you to the group " + printable(x.name) + ".");
        i.where = x.name;
        i.to = x.id();
        if (on_incoming) on_incoming(i);
      }
      return true;
    }
  }
  return true;
}

// Keeps one piece. Returns everything once the last one is here.
std::optional<Bytes> RadioNode::piece(const Id& from, const MessageId& of, size_t index, size_t count, const Bytes& data, Kind kind) {
  const Key which{from, of};
  if (std::find(finished_.begin(), finished_.end(), which) != finished_.end()) return std::nullopt;
  auto a = arriving_.find(which);
  if (a == arriving_.end()) {
    // Make room: drop the one that has been quiet the longest. Files don't push out voice.
    auto oldest = arriving_.end();
    size_t same = 0;
    for (auto x = arriving_.begin(); x != arriving_.end(); ++x) {
      if (x->second.kind != kind) continue;
      same++;
      if (oldest == arriving_.end() || x->second.last < oldest->second.last) oldest = x;
    }
    if (same >= (kind == Kind::file ? 2u : 3u)) arriving_.erase(oldest);
    a = arriving_.emplace(which, Arriving{}).first;
    a->second.pieces.resize(count);
    a->second.kind = kind;
  }
  Arriving& r = a->second;
  if (r.pieces.size() != count || r.kind != kind) return std::nullopt;
  r.last = seconds_;
  if (r.pieces[index].empty()) { r.pieces[index] = data; r.have++; }
  if (r.have < count) return std::nullopt;
  Bytes all;
  for (Bytes& x : r.pieces) { all.insert(all.end(), x.begin(), x.end()); Bytes().swap(x); }
  arriving_.erase(a);
  first_time(finished_, which, 64);
  return all;
}

void RadioNode::show(const Incoming& i) {
  const Time age = now() > i.sent ? (now() - i.sent) / 60 : 0;
  const std::string where = i.where.empty() ? "[Private] " : i.to == to_everyone ? "[Public - not private] " : "[" + printable(i.where) + "] ";
  print_((i.emergency ? "*** " : "") + where + printable(i.from.name) + ": " +
         (i.kind == Kind::voice ? "voice message, " + std::to_string(i.seconds) + " seconds"
          : i.kind == Kind::file ? "file, " + printable(i.text) + ", " + std::to_string((i.sound.size() + 1023) / 1024) + " kB" : printable(i.text)) +
         (age >= 5 ? "  (sent " + std::to_string(age) + " minutes ago)" : ""));
  if (i.emergency && level() == Level::admin) {
    alarm_ = i.from.id();
    next_alarm_ = seconds_ + 1;
  }
  if (on_incoming) on_incoming(i);
}

// --- Commands ---

std::optional<Id> RadioNode::find(const std::string& who, bool groups_too) {
  std::optional<Id> found;
  int count = 0;
  if (groups_too)
    for (const Group& g : groups_) if (same_name(g.name, who)) { found = g.id(); count++; }
  for (const auto& p : people_) {
    if (request_code(p.second.pass.key) == who) return p.first;
    if (same_name(p.second.pass.name, who)) { found = p.first; count++; }
  }
  if (count == 1) return found;
  print_(count ? "More than one has that name. Use the code instead. Type: people" : "Nobody by that name. Type: people");
  return std::nullopt;
}

bool RadioNode::run(const std::string& word, const std::string& given) {
  std::string rest = given;
  if (word == "owner" && rest.empty() && owner_) {  // public: it is for whoever wants to join
    print_("owner " + to_hex(owner_->data(), owner_->size()));
  } else if (word == "owner") {
    const auto o = exactly<32>(from_hex(rest));
    if (!o) { print_("Use: owner <the network owner's public key>"); return true; }
    if (!save("owner", bytes_of(*o))) return true;
    set_owner(*o);
    print_("Network set.");
  } else if (word == "name") {
    if (rest.empty() || rest.size() > Pass::max_name) { print_("A name is 1 to 24 characters."); return true; }
    if (!save("name", Bytes(rest.begin(), rest.end()))) return true;
    radio_.name = rest;
    print_("Name saved.");
  } else if (word == "network") {
    network_command(rest);
  } else if (word == "net") {
    net_command(rest);
  } else if (word == "join") {
    if (link_) { print_("Already connected."); return true; }
    ask_now();
    print_("Asking the nearest tower now. Your code is " + request_code(key_.pub));
  } else if (word == "speed") {
    if (rest.empty()) { print_(speed_said_.empty() ? "Use: speed test" : "speed|" + speed_said_); return true; }
    if (!link_) { print_("NO TOWER"); return true; }
    print_(speed_.start(tower_, printable(tower_name())) ? "Testing. It takes up to 20 seconds." : "Not now. A test is running, or there is an emergency.");
  } else if (word == "people") {
    if (!link_) { print_("NO TOWER"); return true; }
    print_("People on this network:");
    show_people_until_ = seconds_ + 10;
    next_people_ = seconds_;
    ask_people();
  } else if (word == "text" || word == "public") {
    if (!now()) { print_("Set the time first."); return true; }
    if (!radio_.credential) { print_("You need a network key first."); return true; }
    Id to = to_everyone;
    std::string say = rest;
    if (word == "text") {
      const size_t colon = rest.find(':');
      const size_t start = colon == std::string::npos ? colon : rest.find_first_not_of(' ', colon + 1);
      if (start == std::string::npos) { print_("Use: text <name or group>: <message>"); return true; }
      const auto who = find(rest.substr(0, colon), true);
      if (!who) return true;
      to = *who;
      say = rest.substr(start);
    }
    if (say.empty() || say.size() > max_text) print_("A message is 1 to 133 characters. Accents and emoji count as more than one.");
    else if (to == to_everyone && !link_) print_("NO TOWER. Public messages are not kept, so it was not sent.");
    else if (!send_text(to, say)) print_("Not sent. Too many messages are waiting.");
    else if (!link_) print_("NO TOWER. It will be sent when one is in range.");
  } else if (word == "group") {
    const std::string what = first_word(rest);
    if (what == "new") {
      print_(now() && add_group(Group::create(rest)) ? "Group made. Add people with: group add <group>: <name>" : "That group can't be made. A name is 1 to 24 characters and can't start with Public, Private or Emergency. 16 groups is the limit.");
    } else if (what == "add" && rest.find(':') != std::string::npos) {
      const size_t colon = rest.find(':');
      const auto g = find(rest.substr(0, colon), true);
      const size_t start = rest.find_first_not_of(' ', colon + 1);
      const auto who = start == std::string::npos ? std::nullopt : find(rest.substr(start), false);
      if (g && who && group(*g)) print_(invite(*who, *group(*g)) ? "Invitation sent." : "Not sent.");
    } else if (what == "leave") {
      const auto g = find(rest, true);
      if (g) print_(leave_group(*g) ? "You left the group." : "That is not a group.");
    } else {
      for (const Group& g : groups_) print_("  " + printable(g.name));
      print_("Use: group new <name>, group add <group>: <person>, group leave <name>");
    }
  } else if (word == "emergency") {
    if (rest == "open" || rest == "close") {
      if (!send_news(rest == "open" ? EmergencyStep::open : EmergencyStep::close)) print_("Only an admin can do that.");
      return true;
    }
    if (!radio_.credential || !now()) { print_("You need a network key first."); return true; }
    const size_t n = call_for_help(rest);
    print_("Calling for help. " + std::to_string(n) + (n == 1 ? " admin." : " admins.") + (link_ ? "" : " NO TOWER: it will go when one is in range.") + " This does not call 911.");
  } else if (word == "helping") {
    print_(next_alarm_ && send_news(EmergencyStep::answer, alarm_) ? "They have been told that you are helping." : "Nobody is waiting for help.");
    next_alarm_ = 0;
  } else {
    return false;
  }
  return true;
}

void RadioNode::status() {
  print_("name         " + (radio_.name.empty() ? "not set" : printable(radio_.name)));
  print_(std::string("network      ") + (owner_ ? to_hex(network_id(*owner_).data(), 16) : "not set"));
  print_(std::string("network key  ") + (radio_.credential ? "saved" : "none yet"));
  print_("unconfirmed  " + std::to_string(unconfirmed_.size()) + " messages");
  print_(link_ ? "tower        " + printable(link_->session().peer.pass.name) : std::string("tower        NO TOWER"));
}

}  // namespace hopcell
