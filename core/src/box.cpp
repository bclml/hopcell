// How a box keeps its owner, and how orders come in from a distance. An order goes: ask, code, order,
// result (BoxStep). The one who sends them is BoxUser, at the end of this file.
#include "hopcell/box.h"

#include "node_util.h"

namespace hopcell {
namespace {
constexpr uint8_t box_version = 1;

// One key for each code, that only this box and this person can work out.
std::optional<Arr<32>> key_with(const SigningKey& mine, const PublicKey& theirs, const char* what, const Arr<16>& code) {
  const auto x = exchange_key_of(theirs);
  const auto s = x ? shared_secret(exchange_key_of(mine), *x) : std::nullopt;
  if (!s) return std::nullopt;
  return keyed_hash(*s, what, bytes_of(code));
}
Arr<32> between(const PublicKey& box, const PublicKey& person) {
  Writer w;
  w.arr(box);
  w.arr(person);
  return hash("HopCell box", w.out);
}
constexpr const char* here_key = "HopCell box here";
constexpr const char* order_key = "HopCell box order";
constexpr const char* alert_key = "HopCell box alert";
constexpr const char* order_mark = "HopCell box order";
constexpr const char* recover_mark = "HopCell box recover";

Bytes to_sign(const PublicKey& box, const Arr<16>& code, const std::string& line) {
  Writer w;
  w.arr(box);
  w.arr(code);
  w.raw(reinterpret_cast<const uint8_t*>(line.data()), line.size());
  return w.out;
}
Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
std::string text(const Bytes& b) { return std::string(b.begin(), b.end()); }

// Names are shown between bars, one thing on each line.
std::string clean(const std::string& s, size_t most) {
  std::string out;
  for (char c : printable(s)) out += c == '|' ? '/' : c;
  if (out.size() > most) {
    size_t n = most;
    while (n && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) n--;  // not in the middle of a letter
    out.resize(n);
  }
  return out;
}
std::optional<KeyHolder> holder_from(std::string rest) {
  const auto k = exactly<32>(from_hex(first_word(rest)));
  if (!k || !exchange_key_of(*k)) return std::nullopt;
  return KeyHolder{*k, clean(rest, Box::max_name)};
}
void put(Writer& w, const std::vector<KeyHolder>& v) {
  w.u8(uint8_t(v.size()));
  for (const auto& h : v) { w.arr(h.key); w.text(h.name); }
}
bool get(Reader& r, std::vector<KeyHolder>& v, size_t most) {
  const size_t n = r.u8();
  if (n > most) return false;
  for (size_t i = 0; i < n; i++) { KeyHolder h; h.key = r.arr<32>(); h.name = r.text(Box::max_name); v.push_back(h); }
  return r.ok();
}
bool holds(const std::vector<KeyHolder>& v, const PublicKey& k) {
  return std::any_of(v.begin(), v.end(), [&](const KeyHolder& h) { return h.key == k; });
}
void drop(std::vector<KeyHolder>& v, const PublicKey& k) {
  v.erase(std::remove_if(v.begin(), v.end(), [&](const KeyHolder& h) { return h.key == k; }), v.end());
}
}  // namespace

std::string RecoveryCode::make() {
  Arr<size> c;
  random_bytes(c.data(), c.size());
  return to_hex(c.data(), c.size());
}
std::optional<SigningKey> RecoveryCode::key(const std::string& code) {
  const auto c = exactly<size>(from_hex(code));
  return c ? std::optional<SigningKey>(SigningKey::from_seed(hash("HopCell box recovery", bytes_of(*c)))) : std::nullopt;
}

// --- Saving ---

bool Box::load() {
  const auto raw = storage_.get("box");
  if (raw) {
    Reader r(*raw);
    std::vector<KeyHolder> owners;
    std::array<Port, max_ports> ports;
    bool good = r.u8() == box_version && get(r, owners, max_owners);
    const std::string name = r.text(max_name);
    for (Port& p : ports) {
      p.use = Use(std::min<uint8_t>(r.u8(), 2));
      p.name = r.text(max_name);
      p.mode = RelayMode(std::min<uint8_t>(r.u8(), 2));
      p.seconds = r.u32();
      p.low = r.u8() != 0;
      p.closed = r.text(max_words);
      p.opened = r.text(max_words);
      p.gap = r.u32();
      p.tell = r.u8() != 0;
      good = good && get(r, p.may, max_may);
    }
    if (!good || !r.done()) {
      // It must not look unclaimed, or the next person to come along could change it.
      damaged_ = true;
      say("The saved owner is damaged. Nobody can use the relays. Type over USB: wipe");
      return false;
    }
    owners_ = owners;
    name_ = name;
    ports_ = ports;
  }
  if (const auto c = storage_.get("boxcode"); c && c->size() == 64) {
    Reader r(*c);
    Recovery x;
    x.key = r.arr<32>();
    x.made_by = r.arr<32>();
    recovery_ = x;
  }
  if (const auto u = storage_.get("uses")) {
    Reader r(*u);
    while (r.ok() && !r.done() && uses_.size() < max_uses) { Used x; x.at = r.u32(); x.text = r.text(200); if (r.ok()) uses_.push_back(x); }
  }
  return true;
}
void Box::begin() {
  if (on_port) for (size_t i = 0; i < max_ports; i++) on_port(i, ports_[i].use, ports_[i].low);
}

bool Box::save() {
  Writer w;
  w.u8(box_version);
  put(w, owners_);
  w.text(name_);
  for (const Port& p : ports_) {
    w.u8(uint8_t(p.use));
    w.text(p.name);
    w.u8(uint8_t(p.mode));
    w.u32(p.seconds);
    w.u8(p.low);
    w.text(p.closed);
    w.text(p.opened);
    w.u32(p.gap);
    w.u8(p.tell);
    put(w, p.may);
  }
  if (storage_.put("box", w.out)) return true;
  say("NOT SAVED: the memory may be full or damaged.");
  return false;
}

void Box::save_uses() {
  if (!uses_changed_ || (uses_saved_ && seconds_ - uses_saved_ < 60)) return;
  uses_changed_ = false;
  uses_saved_ = seconds_ ? seconds_ : 1;
  Writer w;
  for (const Used& u : uses_) { w.u32(u.at); w.text(u.text); }
  storage_.put("uses", w.out);
}
void Box::use(const std::string& t) {
  uses_.push_back({now ? now() : 0, t});
  if (uses_.size() > max_uses) uses_.pop_front();
  uses_changed_ = true;
}

// --- People ---

bool Box::owned_by(const PublicKey& who) const { return !damaged_ && holds(owners_, who); }
bool Box::may_use(const PublicKey& who, size_t i) const {
  return !damaged_ && !owners_.empty() && i < max_ports && (holds(owners_, who) || holds(ports_[i].may, who));
}
std::optional<PublicKey> Box::someone(const Id& id) const {
  if (damaged_) return std::nullopt;
  for (const auto& o : owners_) if (permanent_id(o.key) == id) return o.key;
  if (owners_.empty()) return std::nullopt;
  for (const Port& p : ports_) for (const auto& m : p.may) if (permanent_id(m.key) == id) return m.key;
  return std::nullopt;
}
std::string Box::holder(const PublicKey& who) const {
  for (const auto& o : owners_) if (o.key == who) return o.name.empty() ? "The owner" : o.name;
  for (const Port& p : ports_) for (const auto& m : p.may) if (m.key == who && !m.name.empty()) return m.name;
  return request_code(who);
}
std::string Box::name_of(size_t i) const {
  const Port& p = ports_[i];
  return !p.name.empty() ? p.name : (p.use == Use::sensor ? "Sensor " : "Relay ") + std::to_string(i + 1);
}
std::string Box::box_name() const { return !name_.empty() ? name_ : clean(own_name ? own_name() : "", max_name); }

// --- Relays ---

void Box::set_relay(size_t i, bool on) {
  ports_[i].on = on;
  ports_[i].off_at = 0;
  if (on_relay) on_relay(i, on);
}
void Box::all_off() { for (size_t i = 0; i < max_ports; i++) if (ports_[i].use == Use::relay) set_relay(i, false); }

void Box::press(size_t i, bool on, const PublicKey& who) {
  Port& p = ports_[i];
  if (p.use != Use::relay) { say(name_of(i) + " is not a relay."); return; }
  if (pin && !pin(i)) { say(name_of(i) + " has no pin yet."); return; }
  set_relay(i, on);
  std::string what = on ? "on" : "off";
  if (on && p.mode != RelayMode::on_off) {
    p.off_at = ms_ + p.seconds * 1000;
    if (!p.off_at) p.off_at = 1;
    what = p.mode == RelayMode::pulse ? "pressed" : "on for " + std::to_string(p.seconds) + " s";
  }
  const std::string said = name_of(i) + ": " + what;
  use(said + ", by " + holder(who));
  say(said + ".");
  if (p.tell) alert(owners_, said + ", by " + holder(who), &who);
}

void Box::poll(uint32_t ms) {
  ms_ = ms;
  for (size_t i = 0; i < max_ports; i++)
    if (ports_[i].on && ports_[i].off_at && int32_t(ms - ports_[i].off_at) >= 0) set_relay(i, false);
}

// --- Sensors ---

void Box::sensor(size_t i, bool closed) {
  if (i >= max_ports || ports_[i].use != Use::sensor) return;
  Port& p = ports_[i];
  const bool first = !p.known;
  p.known = true;
  if (first) { p.on = p.told = closed; return; }  // how it was when it started is not news
  if (p.on == closed) return;
  p.on = closed;
  use(name_of(i) + ": " + (closed ? "closed" : "opened"));
  sensor_alert(i);
}
// Not more often than its owner wants. If it has changed by then, that is told as soon as it may be.
void Box::sensor_alert(size_t i) {
  Port& p = ports_[i];
  if (!p.known || p.on == p.told || (p.told_once && seconds_ - p.told_at < p.gap * 60)) return;
  p.told = p.on;
  const std::string& words = p.on ? p.closed : p.opened;
  if (words.empty() || owners_.empty()) return;
  p.told_once = true;
  p.told_at = seconds_;
  std::vector<KeyHolder> to = owners_;
  for (const auto& m : p.may) if (!holds(to, m.key)) to.push_back(m);
  alert(to, name_of(i) + ": " + words, nullptr);
}

void Box::alert(const std::vector<KeyHolder>& to, const std::string& said, const PublicKey* except) {
  for (const auto& h : to) {
    if (except && h.key == *except) continue;
    Alert a{permanent_id(h.key), h.key, {}, {}, seconds_, seconds_ + alert_lasts, 0};
    random_bytes(a.salt.data(), a.salt.size());
    const auto k = key_with(key_, h.key, alert_key, a.salt);
    if (!k) continue;
    Writer in, w;
    in.u32(now ? now() : 0);
    in.raw(bytes(said));
    w.u8(uint8_t(BoxStep::alert));
    w.arr(key_.pub);
    w.arr(a.salt);
    w.raw(seal(*k, 1, between(key_.pub, h.key), in.out));
    a.body = w.out;
    if (alerts_.size() >= max_alerts) alerts_.pop_front();
    alerts_.push_back(a);
  }
}

void Box::tick(uint32_t seconds) {
  seconds_ = seconds;
  for (auto* all : {&codes_, &lost_}) all->erase(std::remove_if(all->begin(), all->end(), [&](const Code& c) { return seconds_ - c.at > code_lasts; }), all->end());
  answered_.erase(std::remove_if(answered_.begin(), answered_.end(), [&](const Answered& a) { return seconds_ - a.at > 60; }), answered_.end());
  alerts_.erase(std::remove_if(alerts_.begin(), alerts_.end(), [&](const Alert& a) { return seconds_ >= a.until; }), alerts_.end());
  for (size_t i = 0; i < max_ports; i++) if (ports_[i].use == Use::sensor) sensor_alert(i);
  int sent = 0;
  for (Alert& a : alerts_) {
    if (seconds_ < a.next || !send) continue;
    if (++sent > 4) break;
    a.next = seconds_ + (++a.tries < 5 ? 5 : 60);
    send(a.to, a.body);
  }
  save_uses();
}

// --- Orders from a distance ---

bool Box::capture(const std::string& line) {
  if (!taking_) return false;
  taking_->push_back(line);
  return true;
}

// Runs a line for someone far away, and gives back what it printed. Who it is was checked in receive().
std::vector<std::string> Box::order(const std::string& line, const PublicKey& who) {
  std::vector<std::string> out;
  auto* const before = taking_;
  taking_ = &out;
  std::string rest = line;
  const std::string word = first_word(rest);
  if (word == "claim" || word == "wipe" || word == "lock") say("Only over USB, at the box.");
  else if (word == "network" || word == "net") say("Only on the radio itself, because it holds a network's key.");
  else if (!command(line, &who)) {
    if (!owned_by(who)) say("Only the owner can do that.");
    else if (run) run(line);
  }
  taking_ = before;
  return out;
}

// Everything that arrives from a distance. An order only counts with a code that this box made up for this
// person less than 15 seconds ago, sealed for this box and signed by them. Each code works once.
void Box::receive(const Id& from, const Bytes& body) {
  Reader r(body);
  const auto step = BoxStep(r.u8());
  if (step == BoxStep::lost) return lost(from, r);
  if (step == BoxStep::recover) return recover(from, r, body);
  if (step != BoxStep::find && step != BoxStep::ask && step != BoxStep::order && step != BoxStep::heard) return;
  const auto who = someone(from);  // looked up every time, so removing somebody works at once
  if (!who || !send) return;
  if (step == BoxStep::find) {
    const auto tag = r.arr<8>();
    if (!r.done()) return;
    const auto last = found_at_.find(from);
    if (last != found_at_.end() && seconds_ - last->second < 2) return;
    if (found_at_.size() > 40) found_at_.clear();
    found_at_[from] = seconds_;
    Arr<16> salt;
    random_bytes(salt.data(), salt.size());
    const auto k = key_with(key_, *who, here_key, salt);
    if (!k) return;
    uint8_t mine = 0;
    for (size_t i = 0; i < max_ports; i++) if (ports_[i].use != Use::off && may_use(*who, i)) mine = uint8_t(mine | 1 << i);
    Writer in, w;
    in.arr(tag);
    in.text(box_name());
    in.u8(uint8_t(owned_by(*who)));
    in.u8(tower);
    in.u8(mine);
    in.u32(version);
    w.u8(uint8_t(BoxStep::here));
    w.arr(key_.pub);
    w.arr(salt);
    w.raw(seal(*k, 1, between(key_.pub, *who), in.out));
    send(from, w.out);
    return;
  }
  if (step == BoxStep::ask) {
    const auto tag = r.arr<8>();
    if (!r.done()) return;
    Code c{from, {}, seconds_};
    random_bytes(c.code.data(), c.code.size());
    auto theirs = [&](const Code& x) { return x.who == from; };
    if (size_t(std::count_if(codes_.begin(), codes_.end(), theirs)) >= codes_each) codes_.erase(std::find_if(codes_.begin(), codes_.end(), theirs));
    if (codes_.size() >= max_codes) codes_.pop_front();
    codes_.push_back(c);
    Writer w;
    w.u8(uint8_t(BoxStep::code));
    w.arr(tag);
    w.arr(c.code);
    send(from, w.out);
    return;
  }
  const auto code = r.arr<16>();
  const Bytes sealed = r.rest();
  if (!r.ok()) return;
  if (step == BoxStep::heard) {
    const auto a = std::find_if(alerts_.begin(), alerts_.end(), [&](const Alert& x) { return x.salt == code && x.to == from; });
    if (a == alerts_.end()) return;
    const auto k = key_with(key_, *who, alert_key, code);
    if (k && open(*k, 2, between(key_.pub, *who), sealed)) alerts_.erase(a);
    return;
  }
  // The answer may have been lost. The same order again gets the same answer, and isn't done twice.
  const auto same = hash("HopCell box order", body);
  for (const Answered& a : answered_)
    if (a.who == from && a.order == same) { for (const Bytes& p : a.parts) send(from, p); return; }
  const auto c = std::find_if(codes_.begin(), codes_.end(), [&](const Code& x) { return x.who == from && x.code == code; });
  if (c == codes_.end() || seconds_ - c->at > code_lasts) return;
  const auto k = key_with(key_, *who, order_key, code);
  const auto plain = k ? open(*k, 1, between(key_.pub, *who), sealed) : std::nullopt;
  if (!plain || plain->size() <= 64) return;  // changed, or not from them. The code stays good for the real one
  Signature sig;
  std::copy(plain->begin(), plain->begin() + 64, sig.begin());
  const std::string line(plain->begin() + 64, plain->end());
  if (!verify(*who, order_mark, to_sign(key_.pub, code, line), sig)) return;
  codes_.erase(c);

  std::string said;
  for (const auto& l : order(line, *who)) said += (said.empty() ? "" : "\n") + l;
  answer(from, *who, code, same, said);
}

void Box::answer(const Id& to, const PublicKey& who, const Arr<16>& code, const Arr<32>& same, const std::string& said) {
  const auto k = key_with(key_, who, order_key, code);
  if (!k) return;
  Answered a{to, same, {}, seconds_};
  size_t at = 0;
  do {
    const size_t n = std::min(part_size, said.size() - at);
    const bool last = at + n >= said.size() || a.parts.size() + 1 >= max_parts;
    Bytes in{uint8_t(last)};
    in.insert(in.end(), said.begin() + long(at), said.begin() + long(at + n));
    Writer w;
    w.u8(uint8_t(BoxStep::result));
    w.arr(code);
    w.u8(uint8_t(a.parts.size()));
    w.raw(seal(*k, uint32_t(2 + a.parts.size()), between(key_.pub, who), in));
    a.parts.push_back(w.out);
    at += n;
    if (last) break;
  } while (at < said.size());
  for (const Bytes& p : a.parts) send(to, p);
  if (answered_.size() >= 4) answered_.pop_front();
  answered_.push_back(std::move(a));
}

// --- When the owner's radio is lost ---

void Box::lost(const Id& from, Reader& r) {
  const auto tag = r.arr<8>();
  if (!r.done() || damaged_ || !recovery_ || owners_.empty() || !send || (lost_at_ && seconds_ - lost_at_ < 2)) return;
  lost_at_ = seconds_ ? seconds_ : 1;
  Code c{from, {}, seconds_};
  random_bytes(c.code.data(), c.code.size());
  lost_.push_back(c);
  if (lost_.size() > 8) lost_.pop_front();
  Writer w;
  w.u8(uint8_t(BoxStep::code));
  w.arr(tag);
  w.arr(c.code);
  send(from, w.out);
}

void Box::recover(const Id& from, Reader& r, const Bytes& body) {
  const auto code = r.arr<16>();
  const auto who = r.arr<32>();
  const Bytes sealed = r.rest();
  if (!r.ok() || !send || permanent_id(who) != from) return;
  const auto same = hash("HopCell box order", body);
  for (const Answered& a : answered_)
    if (a.who == from && a.order == same) { for (const Bytes& p : a.parts) send(from, p); return; }
  const auto c = std::find_if(lost_.begin(), lost_.end(), [&](const Code& x) { return x.who == from && x.code == code; });
  if (c == lost_.end() || seconds_ - c->at > code_lasts || !recovery_ || damaged_) return;
  const auto k = key_with(key_, who, order_key, code);
  const auto plain = k ? open(*k, 1, between(key_.pub, who), sealed) : std::nullopt;
  if (!plain || plain->size() < 64) return;
  lost_.erase(c);  // one try for each
  Signature sig;
  std::copy(plain->begin(), plain->begin() + 64, sig.begin());
  const std::string name(plain->begin() + 64, plain->end());
  const bool good = verify(recovery_->key, recover_mark, to_sign(key_.pub, code, to_hex(who.data(), who.size()) + name), sig) && take_back({who, clean(name, max_name)});
  answer(from, who, code, same, good ? "It is yours again. The code is used up, so make a new one." : "That is not the newest code of this tower.");
}

// The new radio takes the place of the one that made the code. Everything else stays as it was.
bool Box::take_back(const KeyHolder& now_owner) {
  if (!recovery_ || now_owner.key == key_.pub || !exchange_key_of(now_owner.key)) return false;
  const auto before = owners_;
  drop(owners_, recovery_->made_by);
  drop(owners_, now_owner.key);
  if (owners_.size() >= max_owners) { owners_ = before; return false; }
  owners_.insert(owners_.begin(), now_owner);
  if (!save()) { owners_ = before; return false; }
  forget_code();
  codes_.clear();
  use("Taken back with its recovery code, by " + holder(now_owner.key));
  alert(owners_, "Taken back with its recovery code, by " + holder(now_owner.key), &now_owner.key);
  return true;
}

void Box::forget_code() {
  recovery_.reset();
  storage_.put("boxcode", {});
}

// --- Commands ---

// What a phone may do that is connected to a tower of somebody else. A command that isn't here is for
// the owner only, so a new one is safe by default.
bool Box::open_to_all(const std::string& line) {
  std::string rest = line;
  const std::string word = first_word(rest);
  for (const char* w : {"", "status", "id", "report", "people", "requests", "approve", "decline", "notice", "signals", "sensors", "address", "box",
                        "join", "text", "public", "group", "emergency", "packets", "packet"})
    if (word == w) return true;
  // These only look when nothing follows them.
  for (const char* w : {"device", "devices", "lora", "channel", "uplink", "updates", "message", "messages", "talk", "net", "near", "follow", "alone", "place", "board", "map", "log", "speed", "quiet", "history", "relay", "own", "neighbours"})
    if (word == w && rest.empty()) return true;
  // Sending a ready-made message is using the radio, not changing it.
  return word == "message" && rest.size() > 5 && rest.compare(rest.size() - 5, 5, " send") == 0;
}

bool Box::usb_command(const std::string& line) {
  std::string rest = line;
  const std::string word = first_word(rest);
  if (word == "wipe") {
    if (rest != "everything") say("This erases everything here: owner, network, relays and messages. It starts again as new, with a new key. Type: wipe everything");
    else if (on_wipe) on_wipe();
    return true;
  }
  if (word == "recover") {
    const auto k = RecoveryCode::key(first_word(rest));
    const auto h = holder_from(rest);
    if (!k || !h) say("Use: recover <code> <your new radio's key> <your name>");
    else say(!damaged_ && recovery_ && k->pub == recovery_->key && take_back(*h) ? "It is yours again. The code is used up, so make a new one." : "That is not the newest code of this tower.");
    return true;
  }
  if (word != "claim") return false;
  if (claimed()) { say("Already locked to its owner. To start again as new, type: wipe"); return true; }
  std::string name = rest;
  const auto who = first_word(name) == "me" ? std::optional<KeyHolder>(KeyHolder{key_.pub, "This radio"}) : holder_from(rest);
  if (!who || (who->key == key_.pub && tower)) { say(tower ? "Use: claim <your radio's key> <your name>. The app shows the whole line." : "Use: claim <your radio's key> <your name>, or claim me"); return true; }
  owners_ = {*who};
  for (Port& p : ports_) p.may.clear();
  if (!save()) { owners_.clear(); return true; }
  use("Locked to " + holder(who->key));
  say("Locked to " + holder(who->key) + ", code " + request_code(who->key) + ".");
  say("The code of this box is " + request_code(key_.pub) + ". Compare it with the one in the app.");
  return true;
}

// What the app's page of this box shows. One thing on each line, with bars between its parts. The app
// reads it in app/lib/boxes.dart, and skips lines that it doesn't know.
void Box::describe(const PublicKey* who) {
  const bool owner = who && owned_by(*who);
  say("box|" + box_name() + "|" + (tower ? "tower" : "radio") + "|" + std::to_string(version) + "|" + (claimed() ? "locked" : "free") + "|" + (owner ? "owner" : "") + "|" + (health ? health() : "|") + "|" + std::to_string(seconds_));
  if (!who) return;
  if (owner) for (const auto& o : owners_) say("owner|" + to_hex(o.key.data(), 32) + "|" + o.name);
  if (owner && tower) say(std::string("recovery|") + (recovery_ ? "1" : "0"));
  if (owner && more) for (const auto& l : more()) say(l);
  static const char* const uses[] = {"off", "relay", "sensor"};
  static const char* const modes[] = {"switch", "pulse", "timed"};
  for (size_t i = 0; i < max_ports; i++) {
    const Port& p = ports_[i];
    if (!owner && (p.use == Use::off || !may_use(*who, i))) continue;
    say("port|" + std::to_string(i + 1) + "|" + uses[int(p.use)] + "|" + name_of(i) + "|" + modes[int(p.mode)] + "|" + std::to_string(p.seconds) + "|" + (p.low ? "low" : "high") + "|" +
        (p.use == Use::sensor && !p.known ? "?" : p.on ? "1" : "0") + "|" + std::to_string(pin ? pin(i) : 0) + "|" + p.closed + "|" + p.opened + "|" + std::to_string(p.gap) + "|" + (p.tell ? "1" : "0"));
    if (owner) for (const auto& m : p.may) say("may|" + std::to_string(i + 1) + "|" + to_hex(m.key.data(), 32) + "|" + m.name);
  }
  if (owner) for (const Used& u : uses_) say("used|" + std::to_string(u.at) + "|" + clean(u.text, 200));
}

// For a backup. Everything that port_command can set has a line here, also what was never changed, so that
// putting a backup back gives exactly the same box. Owners aren't in it: who owns it must not come out of a file.
std::vector<std::string> Box::settings() const {
  static const char* const uses[] = {"off", "relay", "sensor"};
  const auto with = [](const std::string& s) { return s.empty() ? "" : " " + s; };
  std::vector<std::string> out{"own name" + with(name_)};
  for (size_t i = 0; i < max_ports; i++) {
    const Port& p = ports_[i];
    const std::string relay = "relay " + std::to_string(i + 1) + " ";
    out.push_back(relay + "use " + uses[int(p.use)]);
    out.push_back(relay + "name" + with(p.name));
    out.push_back(relay + "mode " + (p.mode == RelayMode::on_off ? "switch" : (p.mode == RelayMode::pulse ? "pulse " : "timed ") + std::to_string(p.seconds)));
    out.push_back(relay + "level " + (p.low ? "low" : "high"));
    out.push_back(relay + "closed " + (p.closed.empty() ? "-" : p.closed));
    out.push_back(relay + "opened " + (p.opened.empty() ? "-" : p.opened));
    out.push_back(relay + "gap " + std::to_string(p.gap));
    out.push_back(relay + "tell " + (p.tell ? "on" : "off"));
    for (const auto& m : p.may) out.push_back(relay + "allow " + to_hex(m.key.data(), 32) + with(m.name));
  }
  return out;
}

bool Box::command(const std::string& line, const PublicKey* who) {
  std::string rest = line;
  const std::string word = first_word(rest);
  if (word == "box" || ((word == "relay" || word == "own") && rest.empty())) { describe(who); return true; }
  if (word != "relay" && word != "own") return false;
  const bool owner = who && owned_by(*who);
  if (!claimed()) { say("Lock it to its owner first. That is done over USB, so nobody else can."); return true; }
  if (word == "own") {
    if (owner) own(rest, *who); else say("Only the owner can do that.");
    return true;
  }
  const auto n = number(first_word(rest));
  if (!n || *n < 1 || *n > max_ports) { say("There are relays 1, 2 and 3."); return true; }
  const size_t i = *n - 1;
  if (rest == "on" || rest == "off") {
    if (who && may_use(*who, i)) press(i, rest == "on", *who); else say("You may not use that.");
    return true;
  }
  if (owner) port_command(i, rest); else say("Only the owner can do that.");
  return true;
}

void Box::own(std::string rest, const PublicKey& who) {
  const std::string what = first_word(rest);
  const auto before = owners_;
  if (what == "name") {
    name_ = clean(rest, max_name);
    if (save()) say("Name saved.");
  } else if (what == "code") {
    if (!tower) { say("Only a tower has one."); return; }
    // The older one stops working. Nobody can ask for this one again.
    const std::string code = RecoveryCode::make();
    const Recovery x{RecoveryCode::key(code)->pub, who};
    Writer w;
    w.arr(x.key);
    w.arr(x.made_by);
    if (!storage_.put("boxcode", w.out)) { say("NOT SAVED: the memory may be full or damaged."); return; }
    recovery_ = x;
    use("New recovery code, by " + holder(who));
    alert(owners_, "New recovery code, by " + holder(who), &who);
    say("code|" + to_hex(key_.pub.data(), 32) + "|" + code + "|" + box_name());
  } else if (what == "backup") {
    const auto h = holder_from(rest);
    if (!h || h->key == key_.pub) { say("Use: own backup <the other radio's key> <name>"); return; }
    if (holds(owners_, h->key)) { say("That one is already an owner."); return; }
    if (owners_.size() >= max_owners) { say("There is a backup already. Remove that one first."); return; }
    owners_.push_back(*h);
    if (!save()) { owners_ = before; return; }
    use("Backup owner: " + holder(h->key));
    say("Backup owner saved: " + holder(h->key) + ".");
  } else if (what == "remove") {
    const auto k = exactly<32>(from_hex(rest));
    if (!k || !holds(owners_, *k)) { say("That is not an owner."); return; }
    if (owners_.size() < 2) { say("It needs an owner. To hand it over: own give <key> <name>"); return; }
    const std::string gone = holder(*k);
    drop(owners_, *k);
    if (!save()) { owners_ = before; return; }
    codes_.clear();
    forget_code();
    use("No longer an owner: " + gone);
    say(gone + " is no longer an owner.");
  } else if (what == "give") {
    const auto h = holder_from(rest);
    if (!h || (tower && h->key == key_.pub)) { say("Use: own give <the new owner's key> <name>"); return; }
    // The new owner starts with nobody else on any list.
    const auto ports = ports_;
    owners_ = {*h};
    for (Port& p : ports_) p.may.clear();
    if (!save()) { owners_ = before; ports_ = ports; return; }
    codes_.clear();
    forget_code();
    alerts_.clear();
    uses_.clear();
    all_off();
    use("Handed over to " + holder(h->key));
    say("It now belongs to " + holder(h->key) + ".");
  } else if (what == "unlock") {
    const auto ports = ports_;
    owners_.clear();
    for (Port& p : ports_) p.may.clear();
    if (!save()) { owners_ = before; ports_ = ports; return; }
    codes_.clear();
    forget_code();
    alerts_.clear();
    all_off();
    say("Unlocked. The relays are off and stay off until it is locked to someone again.");
  } else {
    say("Use: own name, own code, own backup, own remove, own give, or own unlock");
  }
}

void Box::port_command(size_t i, std::string rest) {
  Port& p = ports_[i];
  const Port before = p;
  const std::string what = first_word(rest);
  if (what == "use" && (rest == "relay" || rest == "sensor" || rest == "off")) {
    const Use u = rest == "relay" ? Use::relay : rest == "sensor" ? Use::sensor : Use::off;
    if (u != p.use) {
      if (p.use == Use::relay) set_relay(i, false);
      p.use = u;
      p.on = p.known = p.told = p.told_once = false;
      p.off_at = 0;
      if (!save()) { p = before; p.on = false; return; }
      if (on_port) on_port(i, p.use, p.low);
    }
    say(name_of(i) + (u == Use::off ? " is off." : u == Use::relay ? " is a relay." : " is a sensor."));
    return;
  }
  if (what == "name") p.name = clean(rest, max_name);
  else if (what == "mode") {
    const std::string mode = first_word(rest);
    const auto s = number(rest);
    if (mode == "switch" && rest.empty()) p.mode = RelayMode::on_off;
    else if (mode == "pulse" && s && *s >= 1 && *s <= max_pulse) { p.mode = RelayMode::pulse; p.seconds = *s; }
    else if (mode == "timed" && s && *s >= 1 && *s <= max_timed) { p.mode = RelayMode::timed; p.seconds = *s; }
    else { say("Use: mode switch, mode pulse <1 to 10 seconds>, or mode timed <seconds, up to a day>"); return; }
    if (p.use == Use::relay && p.on) set_relay(i, false);
  } else if (what == "level" && (rest == "high" || rest == "low")) {
    if (p.use == Use::relay) set_relay(i, false);
    p.low = rest == "low";
  } else if (what == "closed" || what == "opened") {
    (what == "closed" ? p.closed : p.opened) = rest == "-" ? "" : clean(rest, max_words);
  } else if (what == "gap" && number(rest) && *number(rest) <= 1440) p.gap = *number(rest);
  else if (what == "tell" && (rest == "on" || rest == "off")) p.tell = rest == "on";
  else if (what == "allow") {
    const auto h = holder_from(rest);
    if (!h) { say("Use: relay <1 to 3> allow <their key> <name>"); return; }
    if (holds(owners_, h->key)) { say("An owner may always use it."); return; }
    drop(p.may, h->key);
    if (p.may.size() >= max_may) { p = before; say("The list is full. It holds " + std::to_string(max_may) + " people."); return; }
    p.may.push_back(*h);
    if (!save()) { p = before; return; }
    use(name_of(i) + ": added " + holder(h->key));
    say(holder(h->key) + " may use " + name_of(i) + ".");
    return;
  } else if (what == "remove") {
    const auto k = exactly<32>(from_hex(rest));
    if (!k || !holds(p.may, *k)) { say("That person is not on the list."); return; }
    const std::string gone = holder(*k);
    drop(p.may, *k);
    if (!save()) { p = before; return; }
    const Id id = permanent_id(*k);
    codes_.erase(std::remove_if(codes_.begin(), codes_.end(), [&](const Code& c) { return c.who == id; }), codes_.end());
    alerts_.erase(std::remove_if(alerts_.begin(), alerts_.end(), [&](const Alert& a) { return a.to == id; }), alerts_.end());
    use(name_of(i) + ": removed " + gone);
    say("Removed. " + gone + " can no longer use " + name_of(i) + ".");
    return;
  } else {
    say("Use: relay <1 to 3> on, off, use, name, mode, level, closed, opened, gap, tell, allow or remove");
    return;
  }
  if (!save()) { p = before; return; }
  if (what == "level" && on_port) on_port(i, p.use, p.low);
  say("Saved.");
}

// --- A person's radio ---

void BoxUser::load() {
  const auto raw = storage_.get("boxes");
  if (!raw) return;
  Reader r(*raw);
  while (r.ok() && !r.done() && kept_.size() < max_kept) {
    Known k;
    k.key = r.arr<32>();
    k.name = r.text(Box::max_name);
    k.owner = r.u8() != 0;
    k.tower = r.u8() != 0;
    k.ports = r.u8();
    k.version = r.u32();
    if (r.ok()) kept_.push_back(k);
  }
}
bool BoxUser::save() {
  Writer w;
  for (const Known& k : kept_) { w.arr(k.key); w.text(k.name); w.u8(k.owner); w.u8(k.tower); w.u8(k.ports); w.u32(k.version); }
  return storage_.put("boxes", w.out);
}

bool BoxUser::find() {
  random_bytes(finding_.data(), finding_.size());
  found_.clear();
  Writer w;
  w.u8(uint8_t(BoxStep::find));
  w.arr(finding_);
  return send && send(to_everyone, w.out);
}

bool BoxUser::keep(const PublicKey& box, bool yes) {
  const auto same = [&](const Known& k) { return k.key == box; };
  const auto old = std::find_if(kept_.begin(), kept_.end(), same);
  if (!yes) { if (old == kept_.end()) return true; kept_.erase(old); return save(); }
  if (old != kept_.end()) return true;
  const auto f = std::find_if(found_.begin(), found_.end(), same);
  if (f == found_.end() || kept_.size() >= max_kept) return false;
  kept_.push_back(*f);
  return save();
}

void BoxUser::order(const PublicKey& box, const std::string& line) {
  if (line.empty() || line.size() > 600) return;
  if (std::any_of(orders_.begin(), orders_.end(), [&](const Order& o) { return o.box == box; }) || orders_.size() >= 4) {
    if (on_answer) on_answer(box, State::busy, "");
    return;
  }
  Order o{};
  o.box = box;
  o.id = permanent_id(box);
  o.line = line;
  std::string rest = line;
  if (first_word(rest) == "recover") {  // recover <code> <name>: never sent as it is
    o.recovery = RecoveryCode::key(first_word(rest));
    o.line = clean(rest, Box::max_name);
    if (!o.recovery) { if (on_answer) on_answer(box, State::done, "That is not a recovery code."); return; }
  }
  random_bytes(o.tag.data(), o.tag.size());
  orders_.push_back(o);
  push(orders_.back());
  // Without a tower there is nobody to pass it on.
  if (orders_.back().tries < 0) finish(orders_.size() - 1, State::no_tower, "");
}

void BoxUser::push(Order& o) {
  Bytes b = o.sent;
  if (!o.has_code) {
    Writer w;
    w.u8(uint8_t(o.recovery ? BoxStep::lost : BoxStep::ask));
    w.arr(o.tag);
    b = w.out;
  }
  o.tries++;
  o.next = seconds_ + 2;
  if (!send || !send(o.id, b)) o.tries = -1;
}

void BoxUser::finish(size_t i, State s, const std::string& t) {
  const PublicKey box = orders_[i].box;
  orders_.erase(orders_.begin() + long(i));
  if (on_answer) on_answer(box, s, t);
}

void BoxUser::tick(uint32_t seconds) {
  seconds_ = seconds;
  for (size_t i = 0; i < orders_.size();) {
    Order& o = orders_[i];
    if (seconds_ < o.next) { i++; continue; }
    if (o.tries >= 5) { finish(i, State::no_answer, ""); continue; }
    push(o);
    if (o.tries < 0) { finish(i, State::no_tower, ""); continue; }
    i++;
  }
}

void BoxUser::receive(const Id& from, const Bytes& body) {
  Reader r(body);
  const auto step = BoxStep(r.u8());
  if (step == BoxStep::here || step == BoxStep::alert) {
    const auto box = r.arr<32>();
    const auto salt = r.arr<16>();
    const Bytes sealed = r.rest();
    if (!r.ok() || permanent_id(box) != from) return;
    const auto keeping = std::find_if(kept_.begin(), kept_.end(), [&](const Known& k) { return k.key == box; });
    if (step == BoxStep::alert && keeping == kept_.end()) return;
    const auto k = key_with(key_, box, step == BoxStep::here ? here_key : alert_key, salt);
    const auto plain = k ? open(*k, 1, between(box, key_.pub), sealed) : std::nullopt;
    if (!plain) return;
    Reader in(*plain);
    if (step == BoxStep::alert) {
      const Time at = in.u32();
      const std::string said = printable(text(in.rest()));
      if (!in.ok()) return;
      Writer w;
      w.u8(uint8_t(BoxStep::heard));
      w.arr(salt);
      w.raw(seal(*k, 2, between(box, key_.pub), {}));
      if (send) send(from, w.out);
      if (first_time(heard_, salt, 64) && on_alert) on_alert(box, keeping->name, salt, at, said);
      return;
    }
    Known n;
    n.key = box;
    const auto tag = in.arr<8>();
    n.name = printable(in.text(Box::max_name));
    n.owner = in.u8() != 0;
    n.tower = in.u8() != 0;
    n.ports = in.u8();
    n.version = in.u32();
    if (!in.done() || tag != finding_) return;
    if (keeping != kept_.end()) {
      const bool news = keeping->name != n.name || keeping->owner != n.owner || keeping->ports != n.ports || keeping->version != n.version;
      *keeping = n;
      if (news) save();
    } else if (std::none_of(found_.begin(), found_.end(), [&](const Known& x) { return x.key == box; }) && found_.size() < max_kept) {
      found_.push_back(n);
    }
    if (on_found) on_found(n, keeping != kept_.end());
    return;
  }
  for (size_t i = 0; i < orders_.size(); i++) {
    Order& o = orders_[i];
    if (o.id != from) continue;
    if (step == BoxStep::code) {
      const auto tag = r.arr<8>();
      const auto code = r.arr<16>();
      if (!r.done() || tag != o.tag || o.has_code) return;
      const auto k = key_with(key_, o.box, order_key, code);
      if (!k) return;
      const Signature sig = o.recovery ? sign(*o.recovery, recover_mark, to_sign(o.box, code, to_hex(key_.pub.data(), 32) + o.line)) : sign(key_, order_mark, to_sign(o.box, code, o.line));
      Writer in, w;
      in.arr(sig);
      in.raw(bytes(o.line));
      w.u8(uint8_t(o.recovery ? BoxStep::recover : BoxStep::order));
      w.arr(code);
      if (o.recovery) w.arr(key_.pub);  // the tower doesn't know this radio yet
      w.raw(seal(*k, 1, between(o.box, key_.pub), in.out));
      o.code = code;
      o.sent = w.out;
      o.has_code = true;
      o.tries = 0;
      push(o);
    } else if (step == BoxStep::result) {
      const auto code = r.arr<16>();
      const uint8_t part = r.u8();
      const Bytes sealed = r.rest();
      if (!r.ok() || !o.has_code || code != o.code || part >= Box::max_parts) return;
      const auto k = key_with(key_, o.box, order_key, code);
      const auto plain = k ? open(*k, uint32_t(2 + part), between(o.box, key_.pub), sealed) : std::nullopt;
      if (!plain || plain->empty()) return;
      if ((*plain)[0]) o.last = part;
      o.parts[part] = std::string(plain->begin() + 1, plain->end());
      if (o.last < 0 || o.parts.size() <= size_t(o.last)) return;
      std::string all;
      for (const auto& p : o.parts) all += p.second;
      finish(i, State::done, all);
    }
    return;
  }
}

}  // namespace hopcell
