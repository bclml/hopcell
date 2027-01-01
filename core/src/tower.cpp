// A tower: letting radios join, passing messages on, holding them for people who are away, and keeping
// in step with other towers. Joined networks and votes are in joined.cpp, its settings in handset.cpp.
#include <cmath>
#include <cstdlib>

#include "hopcell/mesh.h"
#include "node_util.h"

namespace hopcell {
namespace {
constexpr uint8_t held_version = 1;
Bytes inside(Inside kind, const Bytes& body = {}) {
  Bytes b{uint8_t(kind)};
  b.insert(b.end(), body.begin(), body.end());
  return b;
}
size_t cost(const Bytes& packet) { return packet.size() + 96; }
}  // namespace

// --- Setting up ---

bool TowerNode::load_network() {
  const auto secret = exactly<32>(storage_.get("hwsecret"));
  const auto raw = storage_.get("pass");
  if (!owner_ || !secret || !raw) return false;
  const auto c = Credential::decode(*raw);
  if (!c) return false;
  tower_.reset(new Tower{key_, *c, *secret, NoticeStore(*owner_, max_notices), {}, &pact_});
  as_radio_.owner = *owner_;
  as_radio_.key = key_;
  as_radio_.hardware = hardware_;
  as_radio_.credential = *c;
  as_radio_.name = c->pass.name;
  if (!start_pact()) print_("The saved joined networks were damaged. Other towers will tell this one again.");
  load_near();
  return true;
}

bool TowerNode::load_notices() {
  const auto raw = storage_.get("notices");
  if (!raw) return true;
  Reader r(*raw);
  while (r.ok() && !r.done()) {
    const auto n = Notice::decode(r.blob(Notice::max_size));
    // Each was checked against the clock before it was saved, so check it as of its own date.
    if (!n || tower_->notices.apply(*n, n->issued) != Result::ok) return false;
    newest_notice_ = std::max(newest_notice_, n->issued);
  }
  return r.ok();
}

bool TowerNode::save_notices() {
  Writer w;
  for (const Bytes& n : tower_->notices.current()) w.blob(n);
  // Bans matter more than the signal map, which other towers have too.
  if (storage_.put("notices", w.out)) return true;
  forget_saved_map();
  return save("notices", w.out);
}

// Private texts are saved, so a power cut doesn't lose them. They stay locked: the tower can't
// read them. Recordings and files are too big for the board's memory and are kept only while it is on.
void TowerNode::save_held() {
  if (!tower_ || !held_changed_ || now() == 0) return;
  held_changed_ = false;
  constexpr size_t most = 60000;
  std::map<Id, const Person*> needed;
  Writer messages;
  uint16_t count = 0;
  for (const auto& w : waiting_) {
    if (!w.keep || w.for_tower || w.kind == Kind::voice || w.kind == Kind::file || messages.out.size() > most / 2) continue;
    const auto from = people_.find(w.from), to = people_.find(w.to);
    if (from == people_.end() || to == people_.end()) continue;
    needed[w.from] = &from->second;
    needed[w.to] = &to->second;
    messages.arr(w.to);
    messages.u32(now() + (w.until - seconds_));
    messages.blob(*w.packet);
    count++;
  }
  Writer w;
  w.u8(held_version);
  w.u16(uint16_t(needed.size()));
  for (const auto& p : needed) w.blob(p.second->credential.encode());
  w.u16(count);
  w.raw(messages.out);
  if (w.out.size() <= most) storage_.put("held", w.out);
}

// Needs the clock, so it runs once the time is set. Damage here only loses messages.
bool TowerNode::load_held() {
  const auto raw = storage_.get("held");
  if (!raw) return true;
  Reader r(*raw);
  if (r.u8() != held_version) return false;
  for (int n = r.u16(); n > 0 && r.ok(); n--) {
    const auto c = Credential::decode(r.blob(Credential::max_size));
    if (c && c->pass.role == Role::client && allowed(*c)) remember(*c);
  }
  for (int n = r.u16(); n > 0 && r.ok(); n--) {
    const Id to = r.arr<16>();
    const Time until = r.u32();
    const Bytes packet = r.blob(1400);
    if (packet.empty() || until <= now() || !people_.count(to)) continue;
    const auto e = Envelope::decode(Bytes(packet.begin() + 1, packet.end()));
    if (!e || !people_.count(e->from)) continue;
    first_time(recent_, Key{e->from, e->id}, 1024);
    hold(*e, to, false, std::make_shared<const Bytes>(packet), seconds_ + (until - now()), true);
  }
  held_changed_ = false;
  return r.ok();
}

bool TowerNode::start() {
  if (!Node::start()) return false;
  // What is for somebody on a home radio goes inside that radio's own connection. Everything else, as before.
  send_ = [this, air = std::move(send_)](const Peer& to, const Bytes& p) {
    if (!at_home(to)) return air(to, p);
    const auto radio = links_.find(to.substr(6));
    if (radio == links_.end() || p.size() > RadioNode::max_home) return;
    Bytes b{uint8_t(Inside::home), uint8_t(to[5])};
    b.insert(b.end(), p.begin(), p.end());
    send_inside(radio, b);
  };
  if (!load_network()) {
    if (storage_.get("pass")) { print_("The saved network is damaged. The radio stays off."); return started_ = false; }
    print_("No network yet. Use: setup <owner key> <hardware secret> <tower key>");
    return true;
  }
  // Losing a ban must never go unnoticed.
  if (!load_notices()) {
    tower_.reset();
    print_("The saved bans are damaged. The radio stays off.");
    return started_ = false;
  }
  // A power cut stops the clock. Carry on from the latest time that is certain to have passed.
  Time known = std::max(newest_notice_, tower_->credential.pass.issued);
  if (const auto c = storage_.get("clock"); c && c->size() == 4) {
    Reader r(*c);
    known = std::max(known, saved_clock_ = r.u32());
  }
  start_clock_at(known);
  load_board();
  load_map();
  if (const auto on = storage_.get("neighbours"); on && on->size() == 1) neighbours_ = (*on)[0] == 1;
  speed_.send = [this](const Peer& to, const Bytes& b) {
    const auto l = links_.find(to);
    if (l != links_.end()) send_inside(l, inside(Inside::speed, b));
  };
  speed_.allowed = [this] { return !emergency_open() && battery_ > 40; };
  return true;
}

// --- The time ---

void TowerNode::start_clock_at(Time t) {
  guess_time(t);
  guess_ = t;
  guess_at_ = seconds_;
}

void TowerNode::save_clock() {
  save_clock_at_ = seconds_ + save_clock_every;
  if (!tower_ || (now() > saved_clock_ ? now() - saved_clock_ : saved_clock_ - now()) < 600) return;
  Writer w;
  w.u32(saved_clock_ = now());
  storage_.put("clock", w.out);
}

void TowerNode::time_was_set() {
  save_clock();
  for (auto l = links_.begin(); l != links_.end(); ++l) if (is_tower(*l)) tell_time(l);
}

void TowerNode::tell_time(Links::iterator to) {
  if (!time_is_sure()) return;  // two towers that are both guessing must not convince each other
  Writer w;
  w.u8(uint8_t(Inside::time));
  w.u32(now());
  send_inside(to, w.out);
}

// Only listens after a restart. A tower or an admin settles it. Until then the last member to say
// decides, but only within a month, so nobody can make everyone's key look expired.
void TowerNode::told_time(Time t, const Pass& by) {
  if (!ours(by) || time_is_sure() || uint64_t(t) + 600 < earliest_time()) return;
  if (by.role == Role::tower || by.level == Level::admin) {
    set_time(t);
    note("The time came from " + printable(by.name) + ".");
    return;
  }
  const uint64_t least = uint64_t(guess_) + (seconds_ - guess_at_);
  if (uint64_t(t) + 86400 < least || t > least + member_may_move) return;
  if (t > now() ? t - now() > 60 : now() - t > 60) note("The time came from " + printable(by.name) + ", until an admin or another tower confirms it.");
  guess_time(t);
}

void TowerNode::note(const std::string& line) {
  log_.push_back(std::to_string(now()) + "  " + line);
  if (log_.size() > 100) log_.pop_front();
  print_(line);
}

// --- Who is connected ---

TowerNode::Links::iterator TowerNode::link_of(const Id& who) {
  return std::find_if(links_.begin(), links_.end(), [&](const auto& l) { return pass_of(l).id() == who; });
}

TowerNode::Links::iterator TowerNode::next_hop(const Person& p, const Id& id) {
  const auto direct = link_of(id);
  if (direct != links_.end() || p.hops == 0) return direct;
  return link_of(p.via);
}

void TowerNode::send_inside(Links::iterator to, const Bytes& plain) {
  const Bytes p = to->second.link.pack(plain);
  if (!p.empty()) send_(to->first, p);
}

void TowerNode::send_update(const Peer& to, const Bytes& plain) {
  if (to == "app") { if (on_app_update) on_app_update(plain); return; }
  const auto l = links_.find(to);
  if (l != links_.end()) send_inside(l, plain);
}

// From a home radio: a packet of one of the people who share it. Only what a person's radio sends is taken, never what
// comes from a tower, and nothing from a home radio inside another one.
void TowerNode::on_home(const Peer& radio, Reader& r) {
  const uint8_t number = r.u8();
  const Bytes p = r.rest();
  if (at_home(radio) || number >= max_at_home || p.empty()) return;
  const Packet type = Packet(p[0]);
  if (type == Packet::hello || type == Packet::proof || type == Packet::data) receive(home_peer(radio, number), p);
}

void TowerNode::connect(const Peer& from, const Session& s, bool ours) {
  const Pass& who = s.peer.pass;
  links_.emplace(from, Connected{Link(s), seconds_, ours});
  if (who.role == Role::client) { remember(s.peer); people_.at(who.id()).tag = s.tag; }
  updater_.greet(from);
  if (who.role == Role::client) send_held_mesh(links_.find(from));
  print_("joined: " + std::string(who.role == Role::tower ? "tower " : "") + printable(who.name));
  papers_at_ = std::min(papers_at_, seconds_ + 1);
  if (who.role == Role::client) send_near(links_.find(from));
  if (who.role == Role::client && !mesh_shout_.empty()) send_own_card(links_.find(from));
}

void TowerNode::receive(const Peer& from, const Bytes& p) {
  if (!started_ || !may_transmit() || !tower_ || now() == 0 || p.empty() || !wants_radio()) return;
  const Bytes body(p.begin() + 1, p.end());
  switch (Packet(p[0])) {
    case Packet::hello: {
      // The tower's own key is checked too, so a removed or expired tower goes quiet.
      if (!allowed(tower_->credential)) return;
      auto j = std::make_unique<TowerJoin>(*tower_);
      if (at_home(from)) {  // whoever approves it sees which radio it came through
        const auto radio = links_.find(from.substr(6));
        if (radio == links_.end()) return;
        j->through(pass_of(*radio).name);
      }
      const auto reply = j->on_hello(body);
      if (!reply) return;
      joining_.erase(from);
      if (joining_.size() >= max_joining) {
        auto oldest = std::min_element(joining_.begin(), joining_.end(), [](const auto& a, const auto& b) { return a.second.since < b.second.since; });
        joining_.erase(oldest);
      }
      joining_.emplace(from, Joining{std::move(j), seconds_});
      send_(from, packet(Packet::reply, *reply));
      return;
    }
    case Packet::proof: {
      const auto it = joining_.find(from);
      if (it == joining_.end()) return;
      const auto j = std::move(it->second.join);
      joining_.erase(it);
      Bytes answer;
      const Result r = j->on_proof(body, now(), answer);
      if (j->made_later() && !time_is_sure()) start_clock_at(*j->made_later());
      if (j->refused()) pact_.met(j->refused()->first, j->refused()->second);
      if (answer.empty()) return;
      if (j->session()) {
        const PublicKey who = j->session()->peer.pass.key;
        if (who == key_.pub || (at_home(from) && j->session()->peer.pass.role != Role::client)) return;
        // One place per radio: a new join replaces its old one.
        for (auto l = links_.begin(); l != links_.end();)
          l = l->first == from || pass_of(*l).key == who ? links_.erase(l) : std::next(l);
        if (links_.size() >= max_connected) { print_("Tower is full."); return; }
        // The answer goes first: anything sent inside the link would be useless without it.
        send_(from, packet(Packet::answer, answer));
        connect(from, *j->session(), false);
        const auto l = links_.find(from);
        if (is_tower(*l)) send_routes();
        if (!emergency_news_.empty() && emergency_open()) send_inside(l, inside(Inside::deliver, emergency_news_));
        return;
      }
      if (r == Result::request_pending) {
        print_("A radio is asking for access. Type: requests");
        for (auto l = links_.begin(); l != links_.end(); ++l) send_requests(l);
      }
      send_(from, packet(Packet::answer, answer));
      return;
    }
    case Packet::reply: {  // this tower is joining another one
      if (!up_ || !up_from_.empty()) return;
      Bytes proof;
      if (up_->on_reply(body, now(), proof) != Result::ok) {
        if (up_->made_later() && !time_is_sure()) start_clock_at(*up_->made_later());
        up_.reset();
        return;
      }
      up_from_ = from;
      send_(from, packet(Packet::proof, proof));
      return;
    }
    case Packet::answer: {
      if (!up_ || from != up_from_) return;
      const Result r = up_->on_answer(body, now());
      if (r == Result::ok && up_->session()) {
        const PublicKey who = up_->session()->peer.pass.key;
        for (auto l = links_.begin(); l != links_.end();) l = l->first == from || pass_of(*l).key == who ? links_.erase(l) : std::next(l);
        connect(from, *up_->session(), true);
        send_routes();
      } else {
        print_(std::string("Could not link to the other tower: ") + name_of(r));
      }
      up_.reset();
      return;
    }
    case Packet::data: {
      const auto it = links_.find(from);
      if (it == links_.end()) return;
      const auto plain = it->second.link.unpack(p);
      if (!plain) return;
      it->second.heard = seconds_;
      if (!plain->empty()) on_inside(from, *plain);
      else if (!it->second.ours) send_inside(it, {});
      return;
    }
    case Packet::meet: on_meet(from, body); return;
    default: return;
  }
}

void TowerNode::tick(uint32_t seconds) {
  updater_.pause(emergency_open() || battery_ <= 40);
  updater_.tick(seconds);
  seconds_ = seconds;
  if (!started_ || !tower_ || now() == 0) return;
  if (!held_loaded_) { held_loaded_ = true; if (!load_held()) print_("Some held messages were damaged and are lost."); }
  for (auto i = joining_.begin(); i != joining_.end();) i = seconds - i->second.since > join_timeout ? joining_.erase(i) : std::next(i);
  for (auto i = links_.begin(); i != links_.end();) i = seconds - i->second.heard > silent_timeout ? links_.erase(i) : std::next(i);
  // Without their home radio, nobody can reach the people who share it.
  for (auto i = links_.begin(); i != links_.end();) i = at_home(i->first) && !links_.count(i->first.substr(6)) ? links_.erase(i) : std::next(i);
  if (seconds_ >= save_clock_at_) save_clock();
  drop_expired();
  pact_tick();
  for (auto& p : people_)
    if (p.second.hops && seconds_ - p.second.route_seen > 3 * routes_every + 5) p.second.hops = 0;
  if (!wants_radio() || !may_transmit()) return;
  announce();

  if (!uplink_.empty() && seconds_ >= up_next_ && std::none_of(links_.begin(), links_.end(), [](const auto& l) { return l.second.ours; })) {
    up_next_ = seconds_ + 10;
    up_from_.clear();
    up_ = std::make_unique<RadioJoin>(as_radio_, &tower_->notices, &pact_);
    send_(uplink_, packet(Packet::hello, up_->hello()));
  }
  for (auto l = links_.begin(); l != links_.end(); ++l)
    if (l->second.ours && seconds_ - l->second.checked >= 10) { l->second.checked = seconds_; send_inside(l, {}); }
  if (seconds_ % routes_every == 0) {
    send_routes();
    for (auto l = links_.begin(); l != links_.end(); ++l) if (is_tower(*l)) tell_time(l);
  }
  // Repeats every ban to the other towers, one at a time, in case one missed it.
  if (seconds_ % 5 == 0 && std::any_of(links_.begin(), links_.end(), is_tower)) {
    const auto all = tower_->notices.current();
    if (!all.empty()) {
      const Bytes n = inside(Inside::notice, all[next_notice_++ % all.size()]);
      for (auto l = links_.begin(); l != links_.end(); ++l) if (is_tower(*l)) send_inside(l, n);
    }
  }
  if (seconds_ % save_every == 0) save_held();
  map_tick();
  neighbour_tick();
  deliver();
}

// --- Keys and bans ---

bool TowerNode::allowed(const Credential& c) const { return tower_->check(c, now()) == Result::ok; }

// A tower whose own key was removed or has expired serves nobody.
bool TowerNode::own_key_works() {
  if (allowed(tower_->credential)) return true;
  if (!links_.empty()) print_("This tower's own key no longer works. Disconnected everyone.");
  links_.clear();
  waiting_.clear();
  people_.clear();
  used_ = 0;
  held_changed_ = true;
  return false;
}

// After a ban or removal arrives. Checking a key means checking signatures, which is slow on a
// small chip, so otherwise it is done only when a member sends something.
void TowerNode::drop_disallowed() {
  if (!own_key_works()) return;
  // Remembered, so that a radio that was voted out can't come back by erasing it.
  for (const auto& p : people_) if (p.second.tag != Id{}) pact_.met(p.second.credential.pass.key, p.second.tag);
  std::vector<Id> gone;
  for (const auto& l : links_) if (is_tower(l) && !ours(pass_of(l)) && !pact_.may_link(pass_of(l).network)) gone.push_back(pass_of(l).id());
  for (const auto& l : links_) if (!allowed(l.second.link.session().peer)) gone.push_back(pass_of(l).id());
  for (const auto& p : people_) if (!allowed(p.second.credential)) gone.push_back(p.first);
  for (const Id& g : gone) forget(g);
}

// Dates are quick to compare, so expired keys are caught at once, even for people who only listen.
void TowerNode::drop_expired() {
  const Time t = now();
  auto expired = [t](const Credential& c) { return c.pass.expires <= t || (c.issuer && c.issuer->expires <= t); };
  if (expired(tower_->credential) && !own_key_works()) return;
  std::vector<Id> gone;
  for (const auto& l : links_) if (expired(l.second.link.session().peer)) gone.push_back(pass_of(l).id());
  for (const auto& p : people_) if (expired(p.second.credential)) gone.push_back(p.first);
  for (const Id& g : gone) forget(g);
}

void TowerNode::forget(const Id& gone) {
  for (auto i = links_.begin(); i != links_.end();) {
    if (pass_of(*i).id() != gone) { ++i; continue; }
    print_("disconnected: " + printable(pass_of(*i).name));
    i = links_.erase(i);
  }
  for (auto w = waiting_.begin(); w != waiting_.end();) {
    if (w->from != gone && w->to != gone) { ++w; continue; }
    used_ -= cost(*w->packet);
    held_changed_ = true;
    w = waiting_.erase(w);
  }
  people_.erase(gone);
}

bool TowerNode::take_notice(const Notice& n, Result& result) {
  const Bytes raw = n.encode();
  const bool fresh = first_time(recent_notices_, hash("Winternet notice seen", raw), 512);
  if (!fresh) { result = Result::ok; return true; }
  if (n.network != network_id(*owner_)) {
    // Another network's decision changes nothing here. Its owner is warned, and decides.
    result = Result::wrong_network;
    warn(n, raw);
    return true;
  }
  result = tower_->notices.apply(n, now());
  // This tower's clock may be behind, after a power cut. The others repeat every ban, so it must count as new
  // when it comes again, or it would be missed until the next restart.
  if (result == Result::not_yet_valid || result == Result::no_clock) { recent_notices_.pop_back(); return true; }
  // A full store may still have taken half of a ban, so save and act on it either way.
  if (result != Result::ok && result != Result::store_full) return true;
  newest_notice_ = std::max(newest_notice_, n.issued);
  drop_disallowed();
  for (auto l = links_.begin(); l != links_.end(); ++l) send_inside(l, inside(Inside::notice, raw));
  return save_notices();
}

// --- People ---

void TowerNode::remember(const Credential& c) {
  const Id id = c.pass.id();
  auto i = people_.find(id);
  if (i == people_.end()) {
    if (people_.size() >= max_people) {
      // Forget whoever has been gone the longest. More are remembered than can be connected. Admins go last: radios
      // learn from this list whom to call for help over LoRa.
      auto oldest = people_.end();
      const auto rank = [](const Person& x) { return std::make_pair(x.credential.pass.level == Level::admin, x.seen); };
      for (auto p = people_.begin(); p != people_.end(); ++p)
        if (link_of(p->first) == links_.end() && (oldest == people_.end() || rank(p->second) < rank(oldest->second))) oldest = p;
      if (oldest != people_.end()) forget(Id(oldest->first));
    }
    i = people_.emplace(id, Person{}).first;
  }
  const bool news = i->second.credential.pass.issued != c.pass.issued || i->second.credential.pass.key != c.pass.key;
  i->second.credential = c;
  i->second.seen = seconds_;
  // Tell everyone who is here. A radio that has just joined asks for the whole list itself.
  if (news)
    for (auto l = links_.begin(); l != links_.end(); ++l)
      if (!is_tower(*l) && pass_of(*l).key != c.pass.key) send_person(l, id);
}

void TowerNode::send_person(Links::iterator to, const Id& person) {
  const Person& p = people_.at(person);
  Writer w;
  w.u8(uint8_t(Inside::person));
  w.u8(link_of(person) != links_.end() || p.hops);
  w.blob(p.credential.encode());
  send_inside(to, w.out);
}

// Tells each neighbour who can be reached through this tower, except through that neighbour.
void TowerNode::send_routes() {
  for (auto l = links_.begin(); l != links_.end(); ++l) {
    if (!is_tower(*l)) continue;
    const Id neighbour = pass_of(*l).id();
    Writer w;
    w.u8(uint8_t(Inside::routes));
    w.u8(1);  // the whole list; 0 if it took more than one packet
    size_t parts = 1;
    for (const auto& p : people_) {
      const bool here = link_of(p.first) != links_.end();
      if (!here && (p.second.hops == 0 || p.second.via == neighbour)) continue;
      if (w.out.size() > 1300) { w.out[1] = 0; send_inside(l, w.out); w.out.resize(2); parts++; }
      w.arr(p.first);
      w.u8(uint8_t(here ? 1 : p.second.hops + 1));
    }
    if (parts > 1) w.out[1] = 0;
    send_inside(l, w.out);
  }
}

void TowerNode::on_routes(const Id& neighbour, Reader& r) {
  std::vector<Id> unknown, listed;
  const bool whole = r.u8() == 1;
  while (r.ok() && !r.done()) {
    const Id id = r.arr<16>();
    const uint8_t hops = r.u8();
    if (!r.ok() || hops == 0 || hops > Envelope::max_relays) continue;
    listed.push_back(id);
    const auto p = people_.find(id);
    if (p == people_.end()) { if (unknown.size() < 32) unknown.push_back(id); continue; }
    Person& who = p->second;
    if (who.hops && who.via != neighbour && who.hops <= hops) continue;
    // Out of reach until now, so anything held for them can go this way.
    if (!who.hops && link_of(id) == links_.end())
      for (auto& w : waiting_) if (!w.for_tower && w.to == id) w.next = 0;
    who.via = neighbour;
    who.hops = hops;
    who.route_seen = who.seen = seconds_;
  }
  // Someone who used to be reachable that way and is no longer listed has gone.
  if (whole && r.done())
    for (auto& p : people_)
      if (p.second.hops && p.second.via == neighbour && std::find(listed.begin(), listed.end(), p.first) == listed.end()) p.second.hops = 0;
  const auto l = link_of(neighbour);
  if (l == links_.end()) return;
  for (const Id& id : unknown) send_inside(l, inside(Inside::who, bytes_of(id)));
}

// --- Messages ---

// What a member sends is checked here, by their own tower. A changed radio can't get around it.
Answer TowerNode::permission(Person& who, const Envelope& e) {
  const Pass& p = who.credential.pass;
  who.new_minute(seconds_);
  const bool open_channel = e.is_public() || e.to_group();
  if (e.kind == Kind::live) {
    if (!may_talk_live(p.level, emergency_open())) return Answer::no_permission;
    if (++who.live > live_per_minute) return Answer::slow_down;
    // One admin at a time, and not for ever.
    const bool quiet = seconds_ - spoke_ > 1;
    if (speaker_ != p.id() && !quiet) return Answer::line_busy;
    if (rested_ == p.id() && seconds_ < rest_until_ && quiet) return Answer::line_busy;
    if (speaker_ != p.id() || quiet) { speaker_ = p.id(); speaking_since_ = seconds_; note("live voice: " + printable(p.name)); }
    if (seconds_ - speaking_since_ >= live_limit) {
      rested_ = p.id();  // let someone else in before this one starts again
      rest_until_ = seconds_ + 10;
      return Answer::line_busy;
    }
    spoke_ = seconds_;
    return Answer::sent;
  }
  if (e.kind == Kind::emergency) return p.level == Level::admin ? Answer::sent : Answer::no_permission;
  if (e.emergency() && open_channel) {
    // Private calls for help are never blocked.
    if (!tower_->notices.may_use_emergency_voice(p, now())) return Answer::no_permission;
  }
  if (e.kind == Kind::voice) {
    if (e.is_public() && !e.emergency()) {
      if (!may_send_public(p.level, e.range())) return Answer::no_permission;
      if (battery_ <= 40 && !emergency_open()) return Answer::low_power;
    }
    if (who.pieces >= (e.emergency() ? pieces_per_minute : pieces_per_minute * pact_.limits().voice_seconds / 30)) return Answer::slow_down;
    if (e.emergency() && open_channel && p.level != Level::admin) {
      if (who.emergencies >= emergency_recordings * int(VoicePiece::max_pieces)) return Answer::no_permission;
      who.emergencies++;
    }
    who.pieces++;
  } else if (e.kind == Kind::file) {
    if (!pact_.limits().file_kb) return Answer::no_permission;
    if (who.files >= (file_pieces_per_minute * pact_.limits().file_kb + 99) / 100) return Answer::slow_down;
    who.files++;
  } else {
    int& used = e.kind == Kind::receipt ? who.receipts : who.texts;
    if (used >= (e.kind == Kind::receipt ? receipts_per_minute : texts_per_minute)) return Answer::slow_down;
    used++;
  }
  return Answer::sent;
}

std::optional<Answer> TowerNode::take(const Credential& from, const Bytes& raw, Envelope& e) {
  auto decoded = Envelope::decode(raw);
  if (!decoded) return std::nullopt;
  e = *decoded;
  if (e.from != from.pass.id() || e.to == e.from) return Answer::unknown_person;
  if (!e.time_left(now())) return Answer::too_old;
  const bool person = !e.is_public() && !e.to_group();
  if (person && !people_.count(e.to)) return Answer::unknown_person;
  Person& who = people_.at(e.from);
  auto fate = [&] { return !person || next_hop(people_.at(e.to), e.to) != links_.end() ? Answer::sent : Answer::holding; };
  auto& seen = e.kind == Kind::live ? recent_live_ : recent_;
  // The answer may have been lost, so the same message can come again.
  if (std::find(seen.begin(), seen.end(), Key{e.from, e.id}) != seen.end()) return fate();

  // The key is checked in full whenever a member sends something, at most every 10 seconds.
  if (!who.checked || seconds_ - who.checked >= 10) {
    if (!allowed(who.credential)) return Answer::no_permission;
    who.checked = seconds_;
  }
  if (e.kind == Kind::emergency && !take_emergency(e)) return Answer::no_permission;
  const Answer a = permission(who, e);
  if (a != Answer::sent) return a;
  who.seen = seconds_;
  if (e.emergency() && e.kind == Kind::text) note("EMERGENCY from " + printable(who.credential.pass.name));
  // How many towers may pass it on. Local reaches this tower's neighbours.
  e.relays_left = e.first_relays();
  const Answer spread_answer = spread(e, nullptr);
  if (spread_answer == Answer::slow_down) return spread_answer;
  first_time(seen, Key{e.from, e.id}, e.kind == Kind::live ? 256 : 2048);
  return fate();
}

// Anyone can hold a signed message from an admin and send it again later, so the newest one wins.
bool TowerNode::take_emergency(const Envelope& e) {
  const auto p = people_.find(e.from);
  if (p == people_.end() || p->second.credential.pass.level != Level::admin || !allowed(p->second.credential)) return false;
  Opened o;
  if (open_message(e, key_, p->second.credential.pass, now(), o) != Read::ok) return false;
  const auto news = EmergencyNews::decode(o.plain);
  if (!news) return false;
  const std::string by = printable(p->second.credential.pass.name);
  if (news->step == EmergencyStep::answer) {
    const auto who = people_.find(news->person);
    if (who != people_.end()) { who->second.emergencies = 0; note(by + " answered " + printable(who->second.credential.pass.name)); }
    return true;
  }
  if (e.created < emergency_said_) return false;
  emergency_said_ = e.created;
  const bool open = news->step == EmergencyStep::open;
  emergency_until_ = open ? now() + e.time_left(now()) : 0;
  emergency_news_ = open ? e.encode() : Bytes{};
  if (!open) for (auto& x : people_) x.second.emergencies = 0;
  note(open ? "Emergency opened by " + by : "Emergency closed by " + by);
  return true;
}

// From another tower. True means "stop sending it to me".
bool TowerNode::relay(const Id& neighbour, Envelope e) {
  auto& seen = e.kind == Kind::live ? recent_live_ : recent_;
  if (std::find(seen.begin(), seen.end(), Key{e.from, e.id}) != seen.end()) return true;
  if (!e.time_left(now())) return true;
  const bool person = !e.is_public() && !e.to_group();
  // Their keys are needed to check the message. Ask, and it will be sent again shortly.
  for (const Id& id : {e.from, person ? e.to : e.from}) {
    if (people_.count(id)) continue;
    const auto l = link_of(neighbour);
    if (l != links_.end()) send_inside(l, inside(Inside::who, bytes_of(id)));
    return false;
  }
  const Pass& p = people_.at(e.from).credential.pass;
  if (e.kind == Kind::live && !may_talk_live(p.level, emergency_open())) return true;
  if (e.kind == Kind::voice && e.is_public() && !e.emergency() && !may_send_public(p.level, e.range())) return true;
  if (e.emergency() && (e.is_public() || e.to_group()) && !tower_->notices.may_use_emergency_voice(p, now())) return true;
  if (e.kind == Kind::emergency && !take_emergency(e)) return true;
  if (e.emergency() && e.kind == Kind::text) note("EMERGENCY from " + printable(p.name));
  if (spread(e, &neighbour) == Answer::slow_down) return false;
  first_time(seen, Key{e.from, e.id}, e.kind == Kind::live ? 256 : 2048);
  return true;
}

// Works out who gets it next: people here, and neighbour towers.
Answer TowerNode::spread(Envelope e, const Id* came_from) {
  const bool person = !e.is_public() && !e.to_group();
  std::vector<Id> people, towers;
  if (person) {
    people.push_back(e.to);
  } else {
    for (const auto& p : people_) {
      if (p.first == e.from) continue;
      const bool connected = link_of(p.first) != links_.end();
      const bool member = std::find(p.second.groups.begin(), p.second.groups.end(), e.to) != p.second.groups.end();
      if (e.is_public() ? connected : member && lives_here(p.first)) people.push_back(p.first);
    }
    if (e.relays_left > 0)
      for (const auto& l : links_)
        if (is_tower(l) && (!came_from || pass_of(l).id() != *came_from)) towers.push_back(pass_of(l).id());
  }
  const auto here = std::make_shared<const Bytes>(inside(Inside::deliver, e.encode()));
  Envelope onward = e;
  if (onward.relays_left) onward.relays_left--;
  const auto there = std::make_shared<const Bytes>(inside(Inside::deliver, onward.encode()));

  if (e.kind == Kind::live) {  // sent once, never kept: a late piece is no use
    for (const Id& id : people) {
      const auto l = next_hop(people_.at(id), id);
      if (l != links_.end() && (!is_tower(*l) || e.relays_left)) send_inside(l, is_tower(*l) ? *there : *here);
    }
    for (const Id& id : towers) send_inside(link_of(id), *there);
    return Answer::sent;
  }
  if (person && e.kind == Kind::voice) {
    size_t held = 0;
    for (const auto& w : waiting_) held += w.to == e.to && w.kind == Kind::voice;
    if (held >= max_voice_each) return Answer::slow_down;
  }
  if (e.kind == Kind::file) {
    // Files only use room that is free. In a group, whoever is here comes first.
    if (person) {
      size_t held = 0;
      for (const auto& w : waiting_) held += w.to == e.to && w.kind == Kind::file;
      if (held >= max_files_each) return Answer::slow_down;
    } else if (!room_for_file(people.size() + towers.size(), cost(*here))) {
      people.erase(std::remove_if(people.begin(), people.end(), [&](const Id& id) { return link_of(id) == links_.end(); }), people.end());
    }
    if (!room_for_file(people.size() + towers.size(), cost(*here))) return Answer::slow_down;
  }
  const bool keep = !e.is_public();
  const Time left = std::min<Time>(e.time_left(now()), e.emergency() ? 24 * 3600 : pact_.limits().hours * 3600u);
  const size_t copies = people.size() + towers.size();
  if (copies && !make_room(copies * cost(*here), e.from)) return Answer::slow_down;
  const uint32_t until = seconds_ + (keep ? left : std::min<uint32_t>(left, public_for));
  for (const Id& id : people) hold(e, id, false, here, until, keep);
  // A neighbour that is away for more than a few minutes will get it by another way or not at all.
  for (const Id& id : towers) hold(e, id, true, there, seconds_ + std::min<uint32_t>(left, keep ? 600 : public_for), keep);
  deliver();
  return Answer::sent;
}

void TowerNode::hold(const Envelope& e, const Id& to, bool for_tower, const std::shared_ptr<const Bytes>& packet, uint32_t until, bool keep) {
  waiting_.push_back({e.id, e.from, to, packet, e.kind, for_tower, keep, until, seconds_});
  used_ += cost(*packet);
  if (keep) held_changed_ = true;
}

bool TowerNode::room_for_file(size_t copies, size_t bytes) const {
  size_t count = copies, size = copies * bytes;
  for (const auto& w : waiting_) if (w.kind == Kind::file) { count++; size += cost(*w.packet); }
  return count <= max_file_waiting && size <= memory_ / 2 && waiting_.size() + copies <= max_waiting && used_ + copies * bytes <= memory_;
}

// When memory is full, files go first: without one piece, the rest is no use. Then whoever is using the most loses their oldest message. So one person can't
// push out everyone else's.
bool TowerNode::make_room(size_t bytes, const Id& sender) {
  if (bytes > memory_) return false;
  while (used_ + bytes > memory_ || waiting_.size() >= max_waiting) {
    const auto file = std::find_if(waiting_.begin(), waiting_.end(), [](const Waiting& w) { return w.kind == Kind::file; });
    if (file != waiting_.end()) {
      const Id from = file->from, to = file->to;
      for (auto w = waiting_.begin(); w != waiting_.end();) {
        if (w->kind != Kind::file || w->from != from || w->to != to) { ++w; continue; }
        used_ -= cost(*w->packet);
        w = waiting_.erase(w);
      }
      continue;
    }
    std::map<Id, size_t> use;
    use[sender] += bytes;
    for (const auto& w : waiting_) use[w.from] += cost(*w.packet);
    const auto most = std::max_element(use.begin(), use.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    if (most->first == sender) return false;
    const auto w = std::find_if(waiting_.begin(), waiting_.end(), [&](const Waiting& x) { return x.from == most->first; });
    used_ -= cost(*w->packet);
    waiting_.erase(w);
  }
  return true;
}

void TowerNode::deliver() {
  // A few at a time for each radio: emergencies first, then text, voice and files, oldest first.
  // Repeated until that radio says it has them.
  for (auto w = waiting_.begin(); w != waiting_.end();) {
    if (seconds_ < w->until) { ++w; continue; }
    used_ -= cost(*w->packet);
    if (w->keep) held_changed_ = true;
    w = waiting_.erase(w);
  }
  std::map<Peer, int> sent;
  for (int turn = 0; turn < 4; turn++)
    for (auto& w : waiting_) {
      const bool urgent = (*w.packet)[3] & Envelope::is_emergency;
      if (turn != (urgent ? 0 : w.kind == Kind::voice ? 2 : w.kind == Kind::file ? 3 : 1)) continue;
      const auto l = w.for_tower ? link_of(w.to) : next_hop(people_.at(w.to), w.to);
      if (l == links_.end() || sent[l->first] >= 6) continue;
      sent[l->first]++;
      if (seconds_ < w.next) continue;
      // A radio with older firmware never confirms a file, so ask it less and less often.
      w.next = seconds_ + (w.kind == Kind::file && ++w.tries > 20 ? w.tries = 20, 60 : 3);
      if (!w.for_tower && is_tower(*l)) {  // on its way to someone at another tower
        Bytes onward = *w.packet;
        if (onward[4] == 0) { w.next = seconds_ + 60; continue; }
        onward[4]--;
        send_inside(l, onward);
      } else {
        send_inside(l, *w.packet);
      }
    }
}

void TowerNode::on_inside(const Peer& from, const Bytes& plain) {
  const auto l = links_.find(from);
  const Credential peer = l->second.link.session().peer;
  const bool tower = peer.pass.role == Role::tower;
  const Id me = peer.pass.id();
  Reader r(plain);
  switch (Inside(r.u8())) {
    case Inside::message: {
      if (tower) return;
      Envelope e;
      const auto answer = take(peer, r.rest(), e);
      if (!answer) return;
      // Live voice is too frequent to answer unless it was refused.
      if (e.kind == Kind::live && *answer == Answer::sent) return;
      const auto back = links_.find(from);
      if (back == links_.end()) return;
      Writer w;
      w.u8(uint8_t(Inside::answer));
      w.arr(e.id);
      w.u8(uint8_t(*answer));
      send_inside(back, w.out);
      return;
    }
    case Inside::deliver: {
      if (!tower) return;
      const auto e = Envelope::decode(r.rest());
      if (!e || !relay(me, *e) || e->kind == Kind::live) return;
      const auto back = links_.find(from);
      if (back == links_.end()) return;
      Writer w;
      w.u8(uint8_t(Inside::received));
      w.arr(e->from);
      w.arr(e->id);
      send_inside(back, w.out);
      return;
    }
    case Inside::received: {
      const Id sender = r.arr<16>();
      const MessageId id = r.arr<8>();
      if (!r.done()) return;
      for (auto w = waiting_.begin(); w != waiting_.end();) {
        bool theirs = w->from == sender && w->id == id;
        if (theirs && w->to != me) theirs = tower && !w->for_tower && link_of(w->to) == links_.end() && people_.at(w->to).hops && people_.at(w->to).via == me;
        if (!theirs) { ++w; continue; }
        used_ -= cost(*w->packet);
        if (w->keep) held_changed_ = true;
        w = waiting_.erase(w);
      }
      deliver();
      return;
    }
    case Inside::people:
      if (!r.done()) return;
      for (const auto& p : people_)
        if (p.first != me) send_person(l, p.first);
      return;
    case Inside::who: {
      const Id id = r.arr<16>();
      if (r.done() && people_.count(id)) send_person(l, id);
      return;
    }
    case Inside::person: {
      if (!tower) return;
      r.u8();
      const auto c = Credential::decode(r.blob(Credential::max_size));
      if (!r.done() || !c || c->pass.role != Role::client || !allowed(*c)) return;
      const Id id = c->pass.id();
      const auto known = people_.find(id);
      if (known == people_.end() || known->second.credential.pass.issued < c->pass.issued) remember(*c);
      return;
    }
    case Inside::groups: {
      if (tower) return;
      std::vector<Id> g;
      while (r.ok() && !r.done() && g.size() < max_groups) g.push_back(r.arr<16>());
      if (r.done()) people_.at(me).groups = g;
      return;
    }
    case Inside::routes:
      if (tower) on_routes(me, r);
      return;
    case Inside::notice: {
      const auto n = Notice::decode(r.rest());
      Result result;
      if (n) take_notice(*n, result);
      return;
    }
    case Inside::mesh: {
      if (tower) return;
      const Bytes packet = r.rest();
      Person& who = people_.at(me);
      who.new_minute(seconds_);
      if (packet.empty() || packet.size() > 255 || ++who.texts > 2 * texts_per_minute) return;
      // The tower's LoRa radio can't hear itself, so people on this tower get it from here.
      for (auto o = links_.begin(); o != links_.end(); ++o)
        if (o->first != from && !is_tower(*o)) send_inside(o, inside(Inside::mesh, packet));
      hold_mesh(packet);
      if (on_mesh_out) on_mesh_out(packet);
      return;
    }
    case Inside::box: {
      const uint8_t relays = r.u8();
      const auto tag = r.arr<8>();
      const Id to = r.arr<16>(), sender = r.arr<16>();
      const Bytes body = r.rest();
      if (!r.ok() || body.empty() || body.size() > max_box) return;
      if (!tower) {
        // A member can only speak for itself, and not without end.
        Person& who = people_.at(me);
        if (sender != me) return;
        who.new_minute(seconds_);
        if (++who.boxes > boxes_per_minute) return;
      }
      pass_box(&me, std::min(relays, box_relays), tag, to, sender, body);
      return;
    }
    case Inside::board:
      if (!tower) on_board(l, r);
      return;
    case Inside::map: on_map(l, r); return;
    case Inside::home:
      if (!tower) on_home(from, r);
      return;
    case Inside::neighbour: on_neighbours(from, r); return;
    case Inside::pact: on_pact(from, r); return;
    case Inside::speed:
      speed_.receive(from, r.rest());
      return;
    case Inside::time: {
      const Time t = r.u32();
      if (r.done()) told_time(t, peer.pass);
      return;
    }
    case Inside::offer: case Inside::ask: case Inside::data:
      if (owner_) updater_.receive(*owner_, from, Step(plain[0]), r.rest());
      return;
    default: return;
  }
}

void TowerNode::mesh_in(const Bytes& packet) {
  if (!tower_ || packet.empty() || packet.size() > 255 || !wants_radio()) return;
  for (auto l = links_.begin(); l != links_.end(); ++l)
    if (!is_tower(*l)) send_inside(l, inside(Inside::mesh, packet));
  hold_mesh(packet);
}

// A MeshCore text names its receiver by one byte, so some that are kept are for somebody else. Their
// radio throws away what it can't open.
void TowerNode::hold_mesh(const Bytes& packet) {
  const auto to = Mesh::text_for(packet);
  if (!to) return;
  for (const auto& p : people_) {
    if (p.second.credential.pass.key[0] != *to || p.second.hops || link_of(p.first) != links_.end()) continue;
    if (std::any_of(mesh_held_.begin(), mesh_held_.end(), [&](const MeshHeld& m) { return m.to == p.first && Mesh::same_text(m.packet, packet); })) continue;
    auto theirs = [&](const MeshHeld& m) { return m.to == p.first; };
    if (size_t(std::count_if(mesh_held_.begin(), mesh_held_.end(), theirs)) >= max_mesh_each) mesh_held_.erase(std::find_if(mesh_held_.begin(), mesh_held_.end(), theirs));
    if (mesh_held_.size() >= max_mesh_held) mesh_held_.pop_front();
    mesh_held_.push_back({p.first, packet, seconds_ + 24 * 3600});
  }
}
void TowerNode::send_held_mesh(Links::iterator to) {
  if (to == links_.end()) return;
  const Id who = pass_of(*to).id();
  for (auto m = mesh_held_.begin(); m != mesh_held_.end();) {
    if (m->to != who) { ++m; continue; }
    if (m->until > seconds_) send_inside(to, inside(Inside::mesh, m->packet));
    m = mesh_held_.erase(m);
  }
}

// --- Orders for boxes ---

bool TowerNode::send_box(const Id& to, const Bytes& body) {
  if (!tower_ || body.empty() || body.size() > max_box || !wants_radio()) return false;
  Arr<8> tag;
  random_bytes(tag.data(), tag.size());
  pass_box(nullptr, box_relays, tag, to, permanent_id(key_.pub), body);
  return true;
}

void TowerNode::pass_box(const Id* came_from, uint8_t relays, const Arr<8>& tag, const Id& to, const Id& from, const Bytes& body) {
  if (!first_time(recent_boxes_, tag, 256)) return;
  const bool everyone = to == to_everyone;
  const Id me = permanent_id(key_.pub);
  if (came_from && on_box && (everyone || to == me)) on_box(from, body);
  if (to == me) return;
  const auto packet = [&](uint8_t left) {
    Writer w;
    w.u8(uint8_t(Inside::box));
    w.u8(left);
    w.arr(tag);
    w.arr(to);
    w.arr(from);
    w.raw(body);
    return w.out;
  };
  if (!everyone) {
    const auto l = link_of(to);
    if (l != links_.end()) { send_inside(l, packet(relays)); return; }
  }
  for (auto l = links_.begin(); l != links_.end(); ++l) {
    const Id who = pass_of(*l).id();
    if (who == from || (came_from && who == *came_from)) continue;
    if (is_tower(*l) ? relays > 0 : everyone) send_inside(l, packet(uint8_t(is_tower(*l) ? relays - 1 : relays)));
  }
}

// --- The bulletin board ---

void TowerNode::load_board() {
  const auto raw = storage_.get("board");
  if (!raw) return;
  Reader r(*raw);
  while (r.ok() && !r.done() && board_.size() < max_notes) {
    Note n;
    n.id = r.arr<4>();
    n.by = r.arr<16>();
    n.name = r.text(Pass::max_name);
    n.at = r.u32();
    n.until = r.u32();
    n.text = r.text(max_note);
    if (r.ok()) board_.push_back(n);
  }
}
void TowerNode::save_board() {
  Writer w;
  for (const Note& n : board_) { w.arr(n.id); w.arr(n.by); w.text(n.name); w.u32(n.at); w.u32(n.until); w.text(n.text); }
  save("board", w.out);
}
bool TowerNode::remove_note(const std::string& id) {
  const auto n = std::find_if(board_.begin(), board_.end(), [&](const Note& x) { return to_hex(x.id.data(), 4) == id; });
  if (n == board_.end()) return false;
  board_.erase(n);
  save_board();
  return true;
}

void TowerNode::on_board(Links::iterator from, Reader& r) {
  const Pass who = pass_of(*from);
  const Id me = who.id();
  BoardAnswer a = BoardAnswer::ok;
  board_.erase(std::remove_if(board_.begin(), board_.end(), [&](const Note& n) { return n.until <= now(); }), board_.end());
  const uint8_t what = r.u8();
  Person& p = people_.at(me);
  p.new_minute(seconds_);
  if (++p.texts > texts_per_minute) a = BoardAnswer::too_many;
  else if (what == 2) {
    const uint32_t days = r.u8();
    const std::string text = r.text(max_note);
    if (!r.done() || text.empty() || days < 1 || days > max_note_days) a = BoardAnswer::bad;
    else if (!allowed(p.credential)) a = BoardAnswer::bad;
    else if (size_t(std::count_if(board_.begin(), board_.end(), [&](const Note& n) { return n.by == me; })) >= max_notes_each) a = BoardAnswer::too_many;
    else if (board_.size() >= max_notes) a = BoardAnswer::full;
    else {
      Note n{{}, me, who.name, now(), now() + days * 86400, text};
      random_bytes(n.id.data(), n.id.size());
      board_.push_back(n);
      save_board();
    }
  } else if (what == 3) {
    const auto id = r.arr<4>();
    const auto n = std::find_if(board_.begin(), board_.end(), [&](const Note& x) { return x.id == id; });
    if (!r.done() || (n != board_.end() && n->by != me)) a = BoardAnswer::not_yours;
    else if (n != board_.end()) { board_.erase(n); save_board(); }
  }
  for (const Note& n : board_) {
    Writer w;
    w.u8(uint8_t(Inside::board));
    w.u8(4);
    w.arr(n.id);
    w.u32(n.at);
    w.u32(n.until);
    w.u8(n.by == me);
    w.text(n.name);
    w.text(n.text);
    send_inside(from, w.out);
  }
  send_inside(from, inside(Inside::board, {5, uint8_t(a)}));
}

// --- The signal map ---
//
// Radios bring squares, and ask for the parts they don't have yet. Towers do the same with each other: what is
// new goes on at once, and every map_every seconds one part is compared, in case something was lost on the way
// or a tower was off. All 16 parts take about 11 minutes. Merging is the same in any order, so this ends when
// everyone has the same. It only uses HaLow: over LoRa it would fill the channel.

static std::string map_name(size_t part) { return "map" + std::to_string(part); }  // where a part is saved

void TowerNode::load_map() {
  if (const auto off = storage_.get("mapoff"); off && off->size() == 1 && (*off)[0]) { map_on_ = false; return; }
  for (size_t i = 0; i < SignalMap::parts; i++)
    if (const auto raw = storage_.get(map_name(i).c_str())) map_.load(*raw);
  map_.unsaved = 0;
}

void TowerNode::save_map() {
  // No complaint if there is no room. It is tried again, and other towers have it too.
  for (size_t i = 0; i < SignalMap::parts; i++)
    if (map_.unsaved >> i & 1 && storage_.put(map_name(i).c_str(), map_.save(i))) map_.unsaved &= uint16_t(~(1u << i));
}

// Makes room for something that matters more. The map itself stays, until the power goes.
void TowerNode::forget_saved_map() {
  for (size_t i = 0; i < SignalMap::parts; i++)
    if (storage_.get(map_name(i).c_str())) storage_.put(map_name(i).c_str(), {});
  map_.unsaved = 0xFFFF;
}

void TowerNode::switch_map(bool on) {
  if (on == map_on_ || !save("mapoff", {uint8_t(!on)})) return;
  map_on_ = on;
  if (on) return;
  map_.clear();
  save_map();
}

void TowerNode::map_tick() {
  if (!map_on_) return;
  if (seconds_ % 3600 == 0) map_.drop_old(today());
  if (seconds_ % save_map_every == 0) save_map();
  // It can wait when the battery is low or somebody needs help.
  if (seconds_ % map_every || battery_ <= 40 || emergency_open()) return;
  const size_t part = seconds_ / map_every % SignalMap::parts;
  Writer w;
  w.u8(uint8_t(Inside::map));
  w.u8(uint8_t(MapStep::ask));
  w.u8(uint8_t(part));
  w.u32(map_.check(part));
  for (auto l = links_.begin(); l != links_.end(); ++l) if (is_tower(*l)) send_inside(l, w.out);
}

void TowerNode::on_map(Links::iterator from, Reader& r) {
  const bool tower = is_tower(*from);
  const auto step = MapStep(r.u8());
  const auto answer = [&](MapStep s, uint8_t what, std::optional<uint16_t> count, MapAnswer a) {
    Writer w;
    w.u8(uint8_t(Inside::map));
    w.u8(uint8_t(s));
    w.u8(what);
    if (count) w.u16(*count);
    w.u8(uint8_t(a));
    send_inside(from, w.out);
  };
  MapAnswer a = !map_on_ ? MapAnswer::off : emergency_open() || battery_ <= 40 ? MapAnswer::wait : MapAnswer::ok;
  if (!tower) {
    Person& p = people_.at(pass_of(*from).id());
    p.new_minute(seconds_);
    if (a == MapAnswer::ok && ++p.maps > maps_per_minute) a = MapAnswer::wait;
  }

  if (step == MapStep::ask) {
    const uint8_t part = r.u8();
    const uint32_t check = r.u32();
    if (!r.done() || part >= SignalMap::parts) return;
    if (a != MapAnswer::ok) return answer(MapStep::end, part, uint16_t(0), a);
    if (check == map_.check(part)) return answer(MapStep::end, part, uint16_t(0xFFFF), a);
    const auto all = map_.part(part);
    for (size_t i = 0; i < all.size(); i += SignalMap::in_packet) {
      Writer w;
      w.u8(uint8_t(Inside::map));
      w.u8(uint8_t(MapStep::here));
      w.u8(part);
      for (size_t j = i; j < std::min(all.size(), i + SignalMap::in_packet); j++) all[j].write(w);
      send_inside(from, w.out);
    }
    return answer(MapStep::end, part, uint16_t(all.size()), a);
  }

  // Squares. Only a tower may send `here`: a radio never has anything that was asked for.
  if (step != MapStep::give && !(tower && step == MapStep::here)) return;
  const uint8_t number = r.u8();
  std::vector<Square> squares;
  while (r.ok() && !r.done() && squares.size() < SignalMap::in_packet) squares.push_back(Square::read(r));
  if (!r.done() || squares.empty()) a = MapAnswer::bad;
  if (a == MapAnswer::ok) {
    // Only what changed something here goes on, so it can't go round in circles.
    Writer w;
    w.u8(uint8_t(Inside::map));
    w.u8(uint8_t(MapStep::give));
    w.u8(0);
    const size_t before = w.out.size();
    for (const Square& s : squares) if (map_.add(s, today())) s.write(w);
    if (w.out.size() > before)
      for (auto l = links_.begin(); l != links_.end(); ++l) if (l != from && is_tower(*l)) send_inside(l, w.out);
  }
  if (step == MapStep::give && number) answer(MapStep::taken, number, std::nullopt, a);
}

// --- Battery ---

bool TowerNode::wants_radio() const { return battery_ > 10 && (!radio_resting_ || emergency_open()); }

void TowerNode::set_battery(int percent) {
  const int before = battery_;
  battery_ = std::min(100, std::max(0, percent));
  if (battery_ <= 40 && before > 40) note("Battery at " + std::to_string(battery_) + "%. Public voice is off.");
  // Radios are told before it goes quiet. The gap between off and on stops it switching all day.
  if (battery_ < 30 && before >= 30 && tower_)
    for (auto l = links_.begin(); l != links_.end(); ++l) send_inside(l, inside(Inside::power, {uint8_t(battery_)}));
  if (battery_ < 25 && !radio_resting_) {
    radio_resting_ = true;
    held_changed_ = true;
    save_held();
    save_map();
    note("Battery at " + std::to_string(battery_) + "%. HaLow is off until 35%, unless there is an emergency.");
  }
  if (battery_ >= 35 && radio_resting_) { radio_resting_ = false; note("Battery is back. HaLow is on."); }
}

// --- Commands ---

std::vector<std::string> TowerNode::settings() const {
  char at[64] = "place off";
  if (lat_ || lon_) std::snprintf(at, sizeof(at), "place %.6f %.6f", lat_ / 1e6, lon_ / 1e6);
  return {at, std::string("map ") + (map_on_ ? "on" : "off"), std::string("updates ") + (updater_.chosen_automatic() ? "on" : "off"),
          std::string("follow ") + (follows_ ? "on" : "off"), std::string("alone ") + (pact_.alone() ? "on" : "off"),
          std::string("neighbours ") + (neighbours_ ? "on" : "off")};
}

bool TowerNode::run(const std::string& word, const std::string& given) {
  std::string rest = given;
  if (word == "setup") {
    if (tower_) { print_("This tower already has a network. Erase it first."); return true; }
    if (!now()) { print_("Set the time first."); return true; }
    const auto owner = exactly<32>(from_hex(first_word(rest)));
    const auto secret = exactly<32>(from_hex(first_word(rest)));
    const auto raw = from_hex(first_word(rest));
    const auto c = raw ? Credential::decode(*raw) : std::nullopt;
    if (!owner || !secret || !c) { print_("Use: setup <owner key> <hardware secret> <tower key>"); return true; }
    const Result r = check_credential(*owner, *c, now());
    if (r != Result::ok || c->pass.role != Role::tower || c->pass.key != key_.pub || c->pass.hardware != hardware_tag(*secret, hardware_)) {
      print_("That key is not for this tower.");
      return true;
    }
    // "pass" goes last: without it, the tower counts as not set up.
    if (!save("owner", bytes_of(*owner)) || !save("hwsecret", bytes_of(*secret)) || !save("pass", *raw)) return true;
    owner_ = owner;
    print_(load_network() ? "Tower is ready." : "Setup failed.");
  } else if (!tower_) {
    print_("Set up the network first.");
    return true;
  } else if (word == "requests") {
    const auto open = tower_->requests.open(now());
    for (const auto& q : open)
      print_(request_code(q.key) + "  key " + to_hex(q.key.data(), q.key.size()) + "  tag " + to_hex(q.hardware.data(), q.hardware.size()) +
             "  \"" + printable(q.name) + "\"  \"" + printable(q.note) + "\"");
    print_(std::to_string(open.size()) + " waiting");
  } else if (word == "approve") {
    const auto raw = from_hex(rest);
    const auto c = raw ? Credential::decode(*raw) : std::nullopt;
    print_(c ? name_of(tower_->requests.approve(*c, tower_->notices, now())) : "Use: approve <key>");
  } else if (word == "decline") {
    bool done = false;
    for (const auto& q : tower_->requests.open(now()))
      if (request_code(q.key) == rest) done = tower_->requests.decline(q.key);
    print_(done ? "declined" : "No request with that code.");
  } else if (word == "notice") {
    const auto raw = from_hex(rest);
    const auto n = raw ? Notice::decode(*raw) : std::nullopt;
    if (!n) { print_("Use: notice <signed notice>"); return true; }
    Result r;
    if (take_notice(*n, r)) print_(name_of(r));
  } else if (word == "people") {
    for (const auto& p : people_)
      print_("  " + printable(p.second.credential.pass.name) + "  " + request_code(p.second.credential.pass.key) +
             (link_of(p.first) != links_.end() ? "  here" : p.second.hops ? "  " + std::to_string(p.second.hops) + " tower(s) away" : "  away"));
  } else if (word == "log") {
    for (const auto& line : log_) print_(line);
  } else if (word == "battery") {
    const auto n = number(rest);
    if (!n || *n > 100) { print_("Use: battery <0 to 100>"); return true; }
    set_battery(int(*n));
  } else if (word == "speed") {
    if (rest.empty()) {
      for (const auto& l : links_) if (is_tower(l)) print_("beside|" + printable(pass_of(l).name));
      if (!speed_said_.empty()) print_("speed|" + speed_said_);
      return true;
    }
    const auto l = std::find_if(links_.begin(), links_.end(), [&](const auto& x) { return is_tower(x) && same_name(pass_of(x).name, rest); });
    if (l == links_.end()) print_("No linked tower has that name.");
    else print_(speed_.start(l->first, printable(pass_of(*l).name)) ? "Testing. It takes up to 20 seconds." : "Not now. A test is running, there is an emergency, or the battery is low.");
  } else if (word == "follow") {
    if (rest == "on" || rest == "off") follow(rest == "on");
    print_(std::string("This tower ") + (follows_ ? "uses the channel that the joined networks vote for" : "keeps its own channel, and can't link to towers on another one") + ". Use: follow on, or follow off");
  } else if (word == "alone") {
    if (rest == "on" || rest == "off") alone(rest == "on");
    print_(std::string("This tower ") + (pact_.alone() ? "is out of the joined networks, and serves only its own network" : "is in the joined networks, if its network joined any") + ". Use: alone on, or alone off");
  } else if (word == "place") {
    std::string more = rest;
    const auto degrees = [&](double least) -> std::optional<int32_t> {
      const std::string s = first_word(more);
      char* end = nullptr;
      const double v = std::strtod(s.c_str(), &end);
      if (s.empty() || *end || !(v >= -least && v <= least)) return std::nullopt;
      return int32_t(std::lround(v * 1e6));
    };
    if (rest == "off") {
      put_at(0, 0);
    } else if (!rest.empty()) {
      const auto lat = degrees(90), lon = degrees(180);
      if (!lat || !lon || !more.empty() || (!*lat && !*lon)) { print_("Use: place <latitude> <longitude>, or place off"); return true; }
      put_at(*lat, *lon);
    }
    char s[120];
    std::snprintf(s, sizeof(s), "This tower is at %.6f, %.6f. Everyone who hears it can read that.", lat_ / 1e6, lon_ / 1e6);
    print_(lat_ || lon_ ? s : "This tower doesn't say where it is.");
  } else if (word == "map") {
    if (rest == "on" || rest == "off") switch_map(rest == "on");
    else if (rest == "clear") { map_.clear(); save_map(); }
    print_(map_on_ ? "This tower keeps the signal map: " + std::to_string(map_.size()) + " squares. Use: map off, or map clear. Linked towers give back what they still have."
                   : "This tower doesn't keep the signal map. Use: map on");
  } else if (word == "neighbours") {
    if (rest == "on" || rest == "off") switch_neighbours(rest == "on");
    print_(neighbours_ ? "This tower carries calls, backups and libraries between neighbours' boxes. Everybody's messages go first. Use: neighbours off"
                       : "This tower doesn't carry anything between neighbours' boxes. Use: neighbours on");
  } else if (word == "near") {
    for (const Near& n : near_) print_("near|" + to_hex(network_id(n.owner).data(), 16) + "|" + printable(n.name) + "|" + std::to_string(n.seen) + "|" + (pact_.knows(network_id(n.owner)) ? "1" : "0"));
    print_(std::to_string(near_.size()) + " other networks met");
  } else if (word == "board") {
    const std::string what = first_word(rest);
    if (what == "remove") print_(remove_note(rest) ? "Note removed." : "No note has that number.");
    else for (const Note& n : board_) print_("note|" + to_hex(n.id.data(), 4) + "|" + printable(n.name) + "|" + std::to_string(n.at) + "|" + printable(n.text));
  } else {
    return false;
  }
  return true;
}

void TowerNode::status() {
  print_(std::string("network      ") + (tower_ ? to_hex(network_id(*owner_).data(), 16) : "not set up"));
  if (!tower_) return;
  print_("tower        " + printable(tower_->credential.pass.name) + ", " + name_of(tower_->notices.check(tower_->credential, now())));
  print_("connected    " + std::to_string(links_.size()));
  print_("waiting      " + std::to_string(waiting_.size()) + " messages, " + std::to_string(used_ / 1024) + " of " + std::to_string(memory_ / 1024) + " kB");
  print_("battery      " + std::to_string(battery_) + "%" + (wants_radio() ? "" : ", HaLow off"));
  print_(std::string("emergency    ") + (emergency_open() ? "OPEN" : "none"));
}

}  // namespace hopcell
