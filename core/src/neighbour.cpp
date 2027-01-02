// The neighbour link: what a home radio does for it, and what a tower does. See neighbour.h for how it works.
#include "hopcell/neighbour.h"

#include <sodium.h>

#include "node_util.h"

namespace hopcell {

// --- The home radio ---

Neighbours::Neighbours(Storage& s, RadioNode& node, Print print) : storage_(s), node_(node), print_(std::move(print)) {
  node_.on_neighbour = [this](NeighbourStep step, const Id& from, const Bytes& body) { received(step, from, body); };
}

void Neighbours::load() {
  const auto saved = storage_.get("neighbours");
  if (!saved) return;
  Reader r(*saved);
  const bool on = r.u8() == 1;
  const std::string code = r.text(16);
  std::vector<Person> people;
  while (r.ok() && !r.done() && people.size() < max_people) {
    Person p;
    p.id = r.arr<16>();
    p.name = r.text(Pass::max_name);
    people.push_back(p);
  }
  if (!r.done()) return;
  on_ = on;
  code_ = code;
  people_ = people;
}

bool Neighbours::save(bool on, const std::string& code, const std::vector<Person>& people) {
  Writer w;
  w.u8(on);
  w.text(code);
  for (const Person& p : people) { w.arr(p.id); w.text(p.name); }
  if (!storage_.put("neighbours", w.out)) { print_("NOT SAVED: neighbours. The memory may be full or damaged."); return false; }
  on_ = on;
  code_ = code;
  people_ = people;
  return true;
}

// 16 letters are 80 bits: too many to guess.
static const char* const letters = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";  // no I, L, O or U
std::string Neighbours::new_code() {
  Arr<16> r{};
  random_bytes(r.data(), r.size());
  std::string s;
  for (const uint8_t b : r) s += letters[b & 31];
  return s;
}

Bytes Neighbours::proof(const std::string& code, const Arr<16>& challenge) {
  const Arr<32> key = hash("HopCell neighbour code", Bytes(code.begin(), code.end()));
  return bytes_of(keyed_hash(key, "HopCell box", bytes_of(challenge)));
}
bool Neighbours::good(const Arr<16>& challenge, const Bytes& given) const {
  if (!on_ || code_.size() != 16) return false;
  const Bytes right = proof(code_, challenge);
  return given.size() == right.size() && sodium_memcmp(given.data(), right.data(), right.size()) == 0;
}

static std::string in_fours(const std::string& code) {
  std::string s;
  for (size_t i = 0; i < code.size(); i++) { if (i && i % 4 == 0) s += '-'; s += code[i]; }
  return s;
}

void Neighbours::command(std::string rest) {
  const std::string what = first_word(rest);
  if (what == "on") {
    if (save(true, code_.empty() ? new_code() : code_, people_)) print_("Saved. Type this code into your box: " + in_fours(code_));
  } else if (what == "off") {
    bye();  // while it still may
    if (!save(false, code_, people_)) return;
    print_("Saved.");
    if (on_off) on_off();
  } else if (what == "code") {  // a new one, for when somebody else has seen the old one
    if (!save(on_, new_code(), people_)) return;
    print_("Saved. Type this code into your box: " + in_fours(code_));
    if (on_off) on_off();
  } else if (what == "use") {  // the code that a box shows as a QR code
    std::string code;
    for (const char c : rest) if (c != '-' && c != ' ') code += c;
    if (code.size() != 16 || code.find_first_not_of(letters) != std::string::npos) { print_("A code has 16 letters and numbers."); return; }
    const bool other = code != code_;
    if (!save(true, code, people_)) return;
    print_("Saved.");
    if (other && on_off) on_off();
  } else if (what == "add") {
    // By name or code, and the app by key: two people can have the same name.
    const auto key = exactly<32>(from_hex(rest));
    const auto id = key ? std::optional<Id>(permanent_id(*key)) : node_.person(rest);
    if (!id) return;  // it said why
    switch (add(*id)) {
      case Added::yes: case Added::already: print_("Saved."); return;
      case Added::unknown: print_("Nobody by that name. Type: people"); return;
      case Added::full: print_("Up to 8 neighbours fit. Remove one first."); return;
      case Added::not_saved: return;
    }
  } else if (what == "remove") {
    const auto is = [&](const Person& p) { return same_name(p.name, rest) || to_hex(p.id.data(), 16) == rest; };
    if (std::none_of(people_.begin(), people_.end(), is)) print_("No neighbour has that name.");
    else if (remove(is)) print_("Saved.");
  } else if (what == "show") {  // for the app. A name is last, because it can hold anything
    print_("neighbours|" + std::string(on_ ? "1" : "0") + "|" + (box_ ? "1" : "0") + "|" + in_fours(code_));
    for (const Person& p : people_) print_("neighbour|" + to_hex(p.id.data(), 16) + "|" + std::to_string(int(p.state)) + "|" + printable(p.name));
  } else {
    static const char* const states[] = {"no answer yet", "ready", "a tower's owner hasn't turned it on", "the tower is saving power, or there is an emergency", "out of reach"};
    print_(std::string("The neighbour link is ") + (!on_ ? "off" : box_ ? "on, and your box is connected" : "on. Your box isn't connected") + ".");
    for (const Person& p : people_) print_("  " + printable(p.name) + ": " + states[int(p.state)]);
    print_("Use: neighbours on, neighbours off, neighbours use <code>, neighbours add <person>, neighbours remove <person>, neighbours code");
  }
}

Neighbours::Person* Neighbours::find(const Id& id) {
  for (Person& p : people_) if (p.id == id) return &p;
  return nullptr;
}

Neighbours::Added Neighbours::add(const Id& id) {
  if (find(id)) return Added::already;
  const auto known = node_.people().find(id);
  if (known == node_.people().end() || id == permanent_id(node_.key())) return Added::unknown;
  if (people_.size() >= max_people) return Added::full;
  auto people = people_;
  Person p;
  p.id = id;
  p.name = known->second.pass.name;
  p.next = seconds_;
  people.push_back(p);
  return save(on_, code_, people) ? Added::yes : Added::not_saved;
}

bool Neighbours::remove(const std::function<bool(const Person&)>& who) {
  auto people = people_;
  people.erase(std::remove_if(people.begin(), people.end(), who), people.end());
  for (Person& p : people_) if (who(p)) hello(p, false);
  return save(on_, code_, people);
}

// The box says it again with every list until it is so. Somebody who isn't on this network is no neighbour.
void Neighbours::from_friend(const Bytes& body) {
  Reader r(body);
  const uint8_t yes = r.u8();
  const Id id = r.arr<16>();
  if (!r.done() || yes > 1 || !on_) return;
  if (!yes) { if (find(id)) remove([&](const Person& p) { return p.id == id; }); return; }
  // They may have joined since this radio last asked who there is.
  if (add(id) == Added::unknown) node_.look_for_people();
}

// Tells a neighbour that the box here is ready for theirs, or no longer is.
void Neighbours::hello(Person& p, bool here) {
  if (!on_ || !node_.send_neighbour(NeighbourStep::hello, p.id, {uint8_t(here)})) return;
  p.said = seconds_;
  p.next = seconds_ + hello_every;
}
void Neighbours::bye() { for (Person& p : people_) if (box_) hello(p, false); }

void Neighbours::box_here(bool yes) {
  if (yes == box_) return;
  if (!yes) bye();
  box_ = yes;
  for (Person& p : people_) p.next = seconds_;
}

Bytes Neighbours::list() const {
  Writer w;
  w.u8(node_.connected());
  w.arr(permanent_id(node_.key()));
  for (const Person& p : people_) {
    w.arr(p.id);
    w.u8(uint8_t(node_.connected() ? p.state : State::away));
    w.text(p.name);
  }
  return w.out;
}

void Neighbours::from_box(const Bytes& body) {
  Reader r(body);
  const Id to = r.arr<16>();
  const auto step = NeighbourStep(r.u8());
  const Bytes packet = r.rest();
  if (!r.ok() || !on_ || !box_ || (step != NeighbourStep::call && step != NeighbourStep::rest) || node_.emergency_open()) return;
  // Nothing goes to somebody who didn't add this radio: it would only take time on the air.
  if (const Person* p = find(to); p && p->state == State::ready) node_.send_neighbour(step, to, packet);
}

void Neighbours::received(NeighbourStep step, const Id& from, const Bytes& body) {
  Person* p = on_ ? find(from) : nullptr;
  if (!p) return;
  switch (step) {
    case NeighbourStep::hello: {
      const bool here = body[0] == 1, known = p->state == State::ready;
      p->state = here ? State::ready : State::silent;
      p->heard = seconds_;
      // So that the other side doesn't wait a minute for this one's.
      if (here && !known && box_) {
        if (seconds_ - p->said >= answer_after) hello(*p, true);
        else p->next = std::min(p->next, p->said + answer_after);  // the last one may have come before they added us
      }
      return;
    }
    case NeighbourStep::call: case NeighbourStep::rest: {
      if (!box_ || p->state != State::ready || !to_box) return;
      Writer w;
      w.arr(from);
      w.u8(uint8_t(step));
      w.raw(body);
      to_box(w.out);
      return;
    }
    case NeighbourStep::sorry:
      if (body[0] >= uint8_t(State::tower_off) && body[0] <= uint8_t(State::away)) p->state = State(body[0]);
      return;
  }
}

void Neighbours::tick(uint32_t seconds) {
  seconds_ = seconds;
  const bool back = node_.connected() && !linked_;
  linked_ = node_.connected();
  for (Person& p : people_) {
    if (back) p.next = seconds_;  // on a tower again, maybe another one
    if (p.state == State::ready && (!node_.connected() || seconds_ - p.heard > gone_after)) p.state = State::silent;
    if (box_ && seconds_ >= p.next) hello(p, true);
  }
}

// --- On the radio's link to its tower ---

// The form on the air: what it is, NeighbourStep, how many more towers may pass it on, to, from, and the rest.
static Bytes neighbour_packet(NeighbourStep step, uint8_t relays, const Id& to, const Id& from, const Bytes& body) {
  Writer w;
  w.u8(uint8_t(Inside::neighbour));
  w.u8(uint8_t(step));
  w.u8(relays);
  w.arr(to);
  w.arr(from);
  w.raw(body);
  return w.out;
}

bool RadioNode::send_neighbour(NeighbourStep step, const Id& to, const Bytes& body) {
  if (!link_ || body.empty() || body.size() > max_neighbour) return false;
  send_inside(neighbour_packet(step, neighbour_relays, to, permanent_id(key_.pub), body));
  return link_ != nullptr;
}

std::optional<Id> RadioNode::person(const std::string& who) { return find(who, false); }

void RadioNode::on_neighbours(Reader& r) {
  const uint8_t step = r.u8();
  r.u8();
  const Id to = r.arr<16>(), from = r.arr<16>(), me = permanent_id(key_.pub);
  const Bytes body = r.rest();
  if (!r.ok() || body.empty() || body.size() > max_neighbour || to != me || from == me || step < 1 || step > 4) return;
  if (on_neighbour) on_neighbour(NeighbourStep(step), from, body);
}

// --- The tower ---

void TowerNode::switch_neighbours(bool on) {
  if (on != neighbours_ && save("neighbours", {uint8_t(on)})) neighbours_ = on;
}

// Counted in bytes, and not in time, because the radio doesn't tell how fast each link is. So it takes the slowest
// speed there is: 0.3 Mbps on a channel 1 MHz wide, 2.9 Mbps on one of 8 MHz. Each packet counts twice, because it
// comes in and goes out on the same channel.
void TowerNode::set_width(int mhz) { neighbour_room_ = mhz >= 8 ? 362500 : 37500; }

bool TowerNode::room_for_neighbour(const Id& sender, bool call, size_t bytes) {
  constexpr size_t around = 56;  // what goes around it on the air
  const size_t cost = 2 * (bytes + around), half = neighbour_room_ / 2;
  Spent& s = spent_[sender];
  if (spent_calls_ + spent_rest_ + cost > half) return false;
  if (call) {
    if (s.calls + cost > max_call_each) return false;
    s.calls += cost;
    spent_calls_ += cost;
    return true;
  }
  // The rest is last of all, after everybody's messages. Those who use it at the same time share it evenly.
  const size_t rest = messages_wait_ ? neighbour_room_ / 16 : neighbour_room_ / 4;
  if (spent_rest_ + cost > rest || s.rest + cost > rest / std::max<size_t>(1, sharing_)) return false;
  s.rest += cost;
  spent_rest_ += cost;
  return true;
}

void TowerNode::neighbour_tick() {
  sharing_ = size_t(std::count_if(spent_.begin(), spent_.end(), [](const auto& s) { return s.second.rest > 0; }));
  spent_.clear();
  spent_calls_ = spent_rest_ = 0;
  messages_wait_ = neighbours_ && std::any_of(waiting_.begin(), waiting_.end(), [&](const Waiting& w) {
    return (w.for_tower ? link_of(w.to) : next_hop(people_.at(w.to), w.to)) != links_.end();
  });
}

void TowerNode::on_neighbours(const Peer& from, Reader& r) {
  const auto l = links_.find(from);
  const bool tower = is_tower(*l);
  const Id me = pass_of(*l).id();
  const uint8_t number = r.u8(), relays = std::min(r.u8(), neighbour_relays);
  const Id to = r.arr<16>(), sender = r.arr<16>();
  const Bytes body = r.rest();
  if (!r.ok() || body.empty() || body.size() > max_neighbour || number < 1 || number > 4 || to == sender || at_home(from)) return;
  const auto step = NeighbourStep(number);
  if (!tower) {  // somebody can only speak for themself, and only a tower says sorry
    Person& who = people_.at(me);
    who.new_minute(seconds_);
    if (sender != me || step == NeighbourStep::sorry || (step == NeighbourStep::hello && ++who.hellos > hellos_per_minute)) return;
  }
  const auto known = people_.find(to);
  const auto next = known == people_.end() ? links_.end() : next_hop(known->second, to);
  const auto why = !neighbours_ ? Neighbours::State::tower_off
                 : emergency_open() || battery_ <= 40 ? Neighbours::State::tower_rests
                 : next == links_.end() || next == l || at_home(next->first) || (is_tower(*next) && !relays) ? Neighbours::State::away
                 : Neighbours::State::ready;
  if (why != Neighbours::State::ready) {
    // Only a hello gets an answer, so that this costs no time on the air.
    if (step == NeighbourStep::hello) send_inside(l, neighbour_packet(NeighbourStep::sorry, neighbour_relays, sender, to, {uint8_t(why)}));
    return;
  }
  const bool data = step == NeighbourStep::call || step == NeighbourStep::rest;
  if (data && !room_for_neighbour(sender, step == NeighbourStep::call, body.size())) return;  // the boxes notice, and slow down
  send_inside(next, neighbour_packet(step, uint8_t(is_tower(*next) ? relays - 1 : relays), to, sender, body));
}

}  // namespace hopcell
