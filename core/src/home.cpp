// A home radio that a whole household shares, and the phones on it. See home.h for how it works.
#include "hopcell/home.h"

#include "node_util.h"

namespace hopcell {

static constexpr uint8_t home_version = 1;

Bytes HomeFrames::wrap(HomeStep step, const Bytes& body) {
  Writer w;
  w.u16(uint16_t(body.size() + 1));
  w.u8(uint8_t(step));
  w.raw(body);
  return w.out;
}

bool HomeFrames::add(const Bytes& bytes, const std::function<void(HomeStep, const Bytes&)>& each) {
  have_.insert(have_.end(), bytes.begin(), bytes.end());
  size_t at = 0;
  // Taken out first: what is done with a frame can end this connection, and that empties have_.
  std::vector<Bytes> whole;
  while (have_.size() - at >= 2) {
    const size_t n = size_t(have_[at]) << 8 | have_[at + 1];
    if (!n || n > most) { have_.clear(); return false; }
    if (have_.size() - at < 2 + n) break;
    whole.emplace_back(have_.begin() + std::ptrdiff_t(at + 2), have_.begin() + std::ptrdiff_t(at + 2 + n));
    at += 2 + n;
  }
  have_.erase(have_.begin(), have_.begin() + std::ptrdiff_t(at));
  for (const Bytes& f : whole) each(HomeStep(f[0]), Bytes(f.begin() + 1, f.end()));
  return true;
}

// --- The home radio ---

Household::Household(Storage& s, RadioNode& node, Handset& own, Print print) : neighbours(s, node, print), storage_(s), node_(node), own_(own), print_(std::move(print)) {
  node_.on_home = [this](uint8_t number, const Bytes& packet) {
    if (number < max_people && people_[number].known) give(number, HomeStep::packet, packet);
  };
  neighbours.to_box = [this](const Bytes& b) { for (size_t i = 0; i < max_people; i++) if (people_[i].box) give(i, HomeStep::carry, b); };
  neighbours.on_off = [this] {
    for (size_t i = 0; i < max_people; i++) if (people_[i].box) { give(i, HomeStep::sorry, {uint8_t(neighbours.on() ? HomeSorry::wrong_code : HomeSorry::off)}); leave(i); }
  };
}

void Household::load() {
  neighbours.load();
  const auto saved = storage_.get("wifi");
  if (!saved) return;
  Reader r(*saved);
  Wifi w;
  w.on = r.u8() == 1;
  w.name = r.text(32);
  w.password = r.text(63);
  if (r.done()) wifi_ = w;
}

bool Household::command(const std::string& word, std::string rest) {
  if (word == "neighbours") { neighbours.command(rest); return true; }
  if (word != "wifi") return false;
  Wifi w = wifi_;
  const std::string what = first_word(rest);
  // In quotes, so that spaces at the start and the end count.
  if (rest.size() >= 2 && rest.front() == '"' && rest.back() == '"') rest = rest.substr(1, rest.size() - 2);
  if (what == "on" || what == "off") {
    w.on = what == "on";
    if (w.on && w.name.empty()) { print_("First give the name of your WiFi: wifi name <name>"); return true; }
    if (w.on && enough_memory && !enough_memory()) { print_("This board has no extra memory, so it can't be a home radio."); return true; }
  } else if (what == "name") {
    if (rest.empty() || rest.size() > 32) { print_("A WiFi name is 1 to 32 characters."); return true; }
    w.name = rest;
  } else if (what == "password") {
    if (!rest.empty() && (rest.size() < 8 || rest.size() > 63)) { print_("A WiFi password is 8 to 63 characters. Nothing for an open one."); return true; }
    w.password = rest;
  } else {
    // One line for the app. The name is last, because it can hold anything.
    const std::string at = address ? address() : "";
    if (what == "show") print_("wifi|" + std::string(wifi_.on ? "1" : "0") + "|" + at + "|" + std::to_string(people()) + "|" + printable(wifi_.name));
    else print_(!wifi_.on ? "Home WiFi is off. Use: wifi name <name>, wifi password <password>, wifi on, wifi off"
                          : at.empty() ? "Home WiFi is on, and not connected to " + printable(wifi_.name) + "." : "Home WiFi is on, at " + at + ". People connected: " + std::to_string(people()));
    return true;
  }
  Writer out;
  out.u8(w.on);
  out.text(w.name);
  out.text(w.password);
  if (!storage_.put("wifi", out.out)) { print_("NOT SAVED: wifi. The memory may be full or damaged."); return true; }
  wifi_ = w;
  print_("Saved.");
  if (!wifi_.on)
    for (size_t i = 0; i < max_people; i++) if (people_[i].open) { give(i, HomeStep::sorry, {uint8_t(HomeSorry::off)}); leave(i); }
  if (on_wifi) on_wifi();
  return true;
}

size_t Household::people() const { return size_t(std::count_if(people_.begin(), people_.end(), [](const Person& p) { return p.known; })); }

void Household::opened(size_t i) {
  if (i >= max_people) return;
  people_[i] = {};
  people_[i].open = true;
  people_[i].since = people_[i].heard = seconds_;
}

void Household::closed(size_t i) { if (i < max_people) box_left(i); }

void Household::box_left(size_t i) {
  const bool box = people_[i].box;
  people_[i] = {};
  if (box) neighbours.box_here(false);
}

void Household::leave(size_t i) {
  box_left(i);
  if (hang_up) hang_up(i);
}

void Household::received(size_t i, const Bytes& bytes) {
  if (i >= max_people || !people_[i].open) return;
  if (!people_[i].frames.add(bytes, [&](HomeStep s, const Bytes& b) { if (people_[i].open) on_frame(i, s, b); })) leave(i);
}

void Household::on_frame(size_t i, HomeStep step, const Bytes& body) {
  Person& p = people_[i];
  p.heard = seconds_;
  if (step == HomeStep::box && !p.known) return on_box(i, body);
  if (p.box) {
    if (step == HomeStep::carry && !many(p)) neighbours.from_box(body);
    else if (step == HomeStep::friends && !many(p)) neighbours.from_friend(body);
    return;
  }
  if (step == HomeStep::hello) {
    Reader r(body);
    const uint8_t version = r.u8();
    const PublicKey key = r.arr<32>();
    if (!r.ok() || version < 1) return leave(i);
    if (p.known) return;
    // The same phone, back after its connection broke off without a word.
    for (size_t o = 0; o < max_people; o++)
      if (o != i && people_[o].known && people_[o].key == key && seconds_ - people_[o].heard > say_every + 5) leave(o);
    p.known = true;
    p.key = key;
    give(i, HomeStep::state, state());
    return;
  }
  if (!p.known) return leave(i);
  if (step == HomeStep::packet) {
    if (!many(p)) node_.send_home(uint8_t(i), body);
  } else if (step == HomeStep::lora) {
    if (seconds_ - p.minute >= 60) { p.minute = seconds_; p.loras = 0; }
    if (body.empty() || body.size() > 255 || ++p.loras > lora_per_minute || !lora_send || !lora_send(body)) return;
    // A radio can't hear itself, so the others in the house get it from here.
    share_lora(body, 0, 0, i);
    own_.heard_lora(body, 0, 0);
  }
}

bool Household::many(Person& p) {
  if (p.second != seconds_) { p.second = seconds_; p.packets = 0; }
  return ++p.packets > packets_per_second;
}

// A box has to show that its owner gave it the code: everybody on the WiFi can connect to this radio.
void Household::on_box(size_t i, const Bytes& body) {
  Person& p = people_[i];
  if (body.empty() || body[0] < 1) return leave(i);
  if (p.box) return;  // still there
  if (!neighbours.on()) { give(i, HomeStep::sorry, {uint8_t(HomeSorry::off)}); return leave(i); }
  if (!p.asked) {
    p.asked = true;
    random_bytes(p.challenge.data(), p.challenge.size());
    Writer w;
    w.u8(home_version);
    w.arr(p.challenge);
    return give(i, HomeStep::box, w.out);
  }
  if (!neighbours.good(p.challenge, Bytes(body.begin() + 1, body.end()))) { give(i, HomeStep::sorry, {uint8_t(HomeSorry::wrong_code)}); return leave(i); }
  // One box for each radio. The last one counts: it may be the same one, back after its connection broke off.
  for (size_t o = 0; o < max_people; o++) if (o != i && people_[o].box) leave(o);
  p.box = true;
  neighbours.box_here(true);
  give(i, HomeStep::neighbours, neighbours.list());
}

void Household::share_lora(const Bytes& packet, int snr, int dbm, size_t except) {
  Bytes b{uint8_t(int8_t(snr)), uint8_t(int8_t(dbm))};
  b.insert(b.end(), packet.begin(), packet.end());
  for (size_t i = 0; i < max_people; i++) if (i != except && people_[i].known) give(i, HomeStep::lora, b);
}

Bytes Household::state() const {
  Writer w;
  w.u8(home_version);
  w.u8(uint8_t((node_.connected() ? 1 : 0) | (own_.lora_works && own_.lora_works() ? 2 : 0)));
  w.u8(uint8_t(int8_t(node_.connected() && rssi ? rssi() : 0)));
  w.arr(node_.owner().value_or(PublicKey{}));
  w.arr(node_.tower_key());
  w.blob(own_.lora.encode());
  w.text(node_.tower_name());
  return w.out;
}

void Household::tick(uint32_t seconds) {
  seconds_ = seconds;
  for (size_t i = 0; i < max_people; i++) {
    const Person& p = people_[i];
    if (p.open && (p.known || p.box ? seconds_ - p.heard > silent_timeout : seconds_ - p.since > hello_timeout)) leave(i);
  }
  neighbours.tick(seconds_);
  if (const Bytes list = neighbours.list(); list != listed_ || seconds_ - listed_at_ >= say_every) {
    listed_ = list;
    listed_at_ = seconds_;
    for (size_t i = 0; i < max_people; i++) if (people_[i].box) give(i, HomeStep::neighbours, list);
  }
  // At once when something changed, such as a lost tower. The signal alone can wait.
  Bytes now = state(), same = now;
  same[2] = 0;
  if (same == said_ && seconds_ - said_at_ < say_every) return;
  said_ = same;
  said_at_ = seconds_;
  for (size_t i = 0; i < max_people; i++) if (people_[i].known) give(i, HomeStep::state, now);
}

// --- The phone ---

static const Board no_pins{{}, {}};
static const Peer the_tower = "tower";  // which one it is, is the home radio's business

HomeGuest::HomeGuest(Storage& s, uint32_t version, Print print) : storage_(s), version_(version), print_(std::move(print)) {}

bool HomeGuest::start() {
  // In place of a chip's number: one that is made up once, and kept as long as the app is installed. The 2 marks it
  // as made up, so it is never the same as a real chip's.
  HardwareId hw{};
  if (const auto saved = exactly<6>(storage_.get("hw"))) {
    hw = *saved;
  } else {
    random_bytes(hw.data(), hw.size());
    hw[0] = uint8_t((hw[0] & 0xFC) | 2);
    if (!storage_.put("hw", bytes_of(hw))) return false;
  }
  say_ = [this](const std::string& line) {
    if (print_) print_(line);
    if (handset_) handset_->on_print(line);
  };
  node_ = std::make_unique<RadioNode>(storage_, hw, canada::halow_radios[0], the_tower,
                                      [this](const Peer&, const Bytes& p) { if (linked_) give(HomeStep::packet, p); }, say_);
  node_->has_no_radio();
  node_->updater().is_version(version_);
  if (!node_->start()) return false;
  handset_ = std::make_unique<Handset>(storage_, *node_, no_pins, say_);
  handset_->lora_works = [this] { return lora_; };
  handset_->lora_send = [this](const Bytes& b) {
    if (!lora_) return false;
    give(HomeStep::lora, b);
    return true;
  };
  handset_->on_listen = [this] {
    uint32_t tag;
    random_bytes(reinterpret_cast<uint8_t*>(&tag), 4);
    if (lora_) give(HomeStep::lora, Mesh::who_is_near(tag));
  };
  handset_->start();
  handset_->to_app = [this](const Bytes& b) { if (to_app) to_app(b); };
  handset_->app_connected(true);
  return true;
}

void HomeGuest::opened() {
  if (!node_) return;
  frames_.clear();
  open_ = true;
  sorry_.reset();
  Writer w;
  w.u8(home_version);
  w.arr(node_->key());
  give(HomeStep::hello, w.out);
}

void HomeGuest::closed() {
  open_ = welcome_ = false;
  lost_way();
}

void HomeGuest::lost_way() {
  linked_ = lora_ = false;
  tower_ = {};
  if (node_ && node_->connected()) node_->look_again();
}

bool HomeGuest::received(const Bytes& bytes) {
  if (!open_ || !node_) return true;
  return frames_.add(bytes, [this](HomeStep step, const Bytes& b) {
    switch (step) {
      case HomeStep::state: on_state(b); return;
      case HomeStep::packet: node_->receive(the_tower, b); return;
      case HomeStep::lora:
        if (b.size() < 3) return;
        if (int8_t(b[1])) handset_->saw_lora(Bytes(b.begin() + 2, b.end()), int8_t(b[1]), int8_t(b[0]), seconds_);
        handset_->heard_lora(Bytes(b.begin() + 2, b.end()), int8_t(b[0]), int8_t(b[1]));
        return;
      case HomeStep::sorry:
        if (!b.empty() && b[0] >= 1 && b[0] <= 2) sorry_ = HomeSorry(b[0]);
        return;
      default: return;
    }
  });
}

void HomeGuest::on_state(const Bytes& body) {
  Reader r(body);
  const uint8_t version = r.u8(), flags = r.u8();
  const int rssi = int8_t(r.u8());
  const PublicKey owner = r.arr<32>(), tower = r.arr<32>();
  const Bytes settings = r.blob(64);
  const std::string name = r.text(Pass::max_name);
  if (!r.ok() || version < 1) return;
  welcome_ = true;
  Writer w;  // still here
  w.u8(home_version);
  w.arr(node_->key());
  give(HomeStep::hello, w.out);

  lora_ = flags & 2;
  handset_->lora = LoraSettings::decode(settings);
  // Somebody new joins the network of the radio they chose. A phone that has a network keeps it: at a friend's house
  // it still belongs to its own, and works there if the two networks joined.
  if (!node_->owner() && owner != PublicKey{}) node_->command("owner " + to_hex(owner.data(), owner.size()));
  const bool linked = flags & 1;
  if (!linked) {
    if (linked_ && node_->connected()) node_->look_again();
    linked_ = false;
    tower_ = {};
    return;
  }
  handset_->saw(Method::halow, "linked", printable(name), rssi, 127, seconds_);
  const bool other = !linked_ || tower != tower_;
  linked_ = true;
  tower_ = tower;
  if (!other) return;
  linked_at_ = seconds_;
  told_ = false;
  node_->look_again();  // this tower doesn't know this phone yet
}

void HomeGuest::tick(uint32_t seconds) {
  seconds_ = seconds;
  if (!node_ || !handset_) return;
  node_->tick(seconds);
  handset_->tick(seconds);
  if (linked_ && !told_ && node_->registration() == Registration::no_tower && seconds_ - linked_at_ > 90) {
    told_ = true;
    say_("The tower doesn't answer phones on a home radio. It may need its firmware update.");
  }
}

}  // namespace hopcell
