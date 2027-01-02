// The neighbour link: the boxes of two neighbours, their home radios, and the towers between them. See neighbour.h.
#include "pretend.h"

#include "hopcell/home.h"

// A home radio with a box on its WiFi.
struct Home {
  Town& t;
  std::string name;
  Handset own;
  Household house;
  HomeFrames frames;
  bool open = false;
  Bytes challenge, list;
  std::vector<Bytes> got;  // what the neighbours' boxes sent: who 16, NeighbourStep, the packet
  int lists = 0, sorry = 0;

  Home(Town& town, const std::string& n)
      : t(town), name(n), own(t.people[n].flash, t[n], esp32s3_board, t.says(n).print()), house(t.people[n].flash, t[n], own, t.says(n).print()) {
    own.start();
    house.load();
    house.send = [this](size_t i, const Bytes& b) {
      if (i) return;
      CHECK(frames.add(b, [&](HomeStep s, const Bytes& f) {
        if (s == HomeStep::box) challenge = Bytes(f.begin() + 1, f.end());
        else if (s == HomeStep::neighbours) { list = f; lists++; }
        else if (s == HomeStep::carry) got.push_back(f);
        else if (s == HomeStep::sorry) sorry = f[0];
        else CHECK(!"not for a box");
      }));
    };
    house.hang_up = [this](size_t i) { if (!i) open = false; };
  }
  std::vector<std::string> ask(const std::string& line) {
    auto& all = t.says(name).all;
    all.clear();
    house.command(line.substr(0, line.find(' ')), line.find(' ') == std::string::npos ? "" : line.substr(line.find(' ') + 1));
    return all;
  }
  std::string code() {
    std::string c;
    for (const auto& l : ask("neighbours show")) if (l.rfind("neighbours|", 0) == 0) c = l.substr(l.rfind('|') + 1);
    c.erase(std::remove(c.begin(), c.end(), '-'), c.end());
    return c;
  }
  void give(HomeStep s, const Bytes& b) { house.received(0, HomeFrames::wrap(s, b)); }
  void connect(const std::string& with) {
    frames.clear();
    sorry = 0;
    open = true;
    house.opened(0);
    give(HomeStep::box, {1});
    if (challenge.size() != 16) return;
    Arr<16> c;
    std::copy(challenge.begin(), challenge.end(), c.begin());
    Bytes b{1};
    const Bytes p = Neighbours::proof(with, c);
    b.insert(b.end(), p.begin(), p.end());
    give(HomeStep::box, b);
  }
  void leave() { open = false; house.closed(0); }
  // What the radio says about a neighbour, or -1 if it isn't on the list.
  int state(const std::string& who) const {
    Reader r(list);
    r.u8();
    r.arr<16>();  // this radio
    while (r.ok() && !r.done()) {
      r.arr<16>();
      const int s = r.u8();
      if (r.text(Pass::max_name) == who) return s;
    }
    return -1;
  }
  void send(const std::string& who, NeighbourStep step, const Bytes& packet) {
    const Id id = permanent_id(t[who].key());
    Bytes b(id.begin(), id.end());
    b.push_back(uint8_t(step));
    b.insert(b.end(), packet.begin(), packet.end());
    give(HomeStep::carry, b);
  }
  void befriend(const std::string& who, bool yes = true) {
    const Id id = permanent_id(t[who].key());
    Bytes b{uint8_t(yes)};
    b.insert(b.end(), id.begin(), id.end());
    give(HomeStep::friends, b);
  }
  size_t bytes() const { size_t n = 0; for (const auto& g : got) n += g.size() - 17; return n; }
};

// Ana and Ben are neighbours on one tower. Cam has nothing to do with it.
struct Street {
  Town t{{"Ana", "Ben", "Cam"}};
  Home ana{t, "Ana"}, ben{t, "Ben"};
  size_t biggest = 0;
  int lora = 0;
  std::function<void()> each;

  Street() {
    t.w.air.lose = [this](const Air::Item& i) { biggest = std::max(biggest, i.data.size()); return false; };
    t.w.tower->on_mesh_out = [this](const Bytes&) { lora++; };
    t.w.air.each_second = [this] {
      const uint32_t s = t.w.air.seconds;
      for (Home* h : {&ana, &ben}) {
        h->house.tick(s);
        if (h->open) h->give(HomeStep::box, {1});  // still there
      }
      if (each) each();
    };
    for (const char* n : {"Ana", "Ben", "Cam"}) t[n].command("people");
    t.w.air.run(3);
  }
  void run(uint32_t s) { t.w.air.run(s); }
  void agree() {
    t.w.tower->command("neighbours on");
    ana.ask("neighbours on");
    ben.ask("neighbours on");
    ana.ask("neighbours add Ben");
    ben.ask("neighbours add Ana");
    ana.connect(ana.code());
    ben.connect(ben.code());
    run(8);
  }
};

static void everybody_has_to_agree() {
  Street s;
  // Off at first, everywhere.
  CHECK(!s.t.w.tower->carries_neighbours() && !s.ana.house.neighbours.on());
  s.ana.connect("0123456789ABCDEF");
  CHECK(s.ana.sorry == int(HomeSorry::off) && !s.ana.open);

  s.ana.ask("neighbours on");
  s.ana.ask("neighbours add Nobody");
  s.ana.ask("neighbours add " + std::string(64, '0'));
  CHECK(s.t.says("Ana").has("Nobody by that name"));
  s.ana.ask("neighbours add " + to_hex(s.t["Ben"].key().data(), 32));
  s.ana.ask("neighbours add Ben");  // the same person again
  s.ana.ask("neighbours show");
  CHECK(s.t.count("Ana", "neighbour|") == 1);
  CHECK(s.ana.code().size() == 16);
  s.ana.connect(s.ana.code());
  s.run(3);
  // The tower's owner hasn't turned it on.
  CHECK(s.ana.open && s.ana.state("Ben") == int(Neighbours::State::tower_off));
  s.t.w.tower->command("neighbours on");
  s.run(65);
  // Now Ben's radio hears it, and doesn't know Ana as a neighbour.
  s.ben.ask("neighbours on");
  s.ben.connect(s.ben.code());
  s.run(65);
  CHECK(s.ben.state("Ana") == -1);
  const auto before = s.t.w.air.seen.size();
  s.ana.send("Ben", NeighbourStep::rest, sound_of(500, 1));
  CHECK(s.t.w.air.queue.empty() && s.t.w.air.seen.size() == before);  // nothing on the air for somebody who didn't agree
  s.ben.ask("neighbours add Ana");
  s.run(65);
  CHECK(s.ana.state("Ben") == int(Neighbours::State::ready) && s.ben.state("Ana") == int(Neighbours::State::ready));

  const Bytes p = sound_of(Node::max_neighbour, 7);
  s.ana.send("Ben", NeighbourStep::call, p);
  s.run(1);
  CHECK(s.ben.got.size() == 1);
  if (s.ben.got.empty()) return;
  const Id a = permanent_id(s.t["Ana"].key());
  CHECK(std::equal(a.begin(), a.end(), s.ben.got[0].begin()) && s.ben.got[0][16] == uint8_t(NeighbourStep::call));
  CHECK(Bytes(s.ben.got[0].begin() + 17, s.ben.got[0].end()) == p);
  CHECK(s.biggest <= 1400 && s.lora == 0);  // it fits in one HaLow packet, and LoRa has no part in it
  s.ana.send("Ben", NeighbourStep::rest, sound_of(Node::max_neighbour + 1, 7));
  s.run(1);
  CHECK(s.ben.got.size() == 1);

  // Ben changes his mind, and it stops at once.
  s.ben.ask("neighbours remove Ana");
  s.run(3);
  CHECK(s.ana.state("Ben") == int(Neighbours::State::silent));
}

static void the_code() {
  Street s;
  s.agree();
  const std::string code = s.ana.code();
  s.ana.leave();
  s.ana.connect("0123456789ABCDEF");
  CHECK(s.ana.sorry == int(HomeSorry::wrong_code) && !s.ana.open);
  // An old proof is worth nothing: each connection has its own question.
  const Bytes first = s.ana.challenge;
  s.ana.connect(code);
  CHECK(s.ana.open && s.ana.challenge != first);
  // A frame before the proof.
  s.ana.leave();
  s.ana.open = true;
  s.ana.house.opened(0);
  s.ana.send("Ben", NeighbourStep::rest, {1, 2, 3});
  CHECK(!s.ana.open);
  // A new code ends the connection of whoever had the old one.
  s.ana.connect(code);
  CHECK(s.ana.open);
  s.ana.ask("neighbours code");
  CHECK(!s.ana.open && s.ana.sorry == int(HomeSorry::wrong_code));
  s.ana.connect(code);
  CHECK(!s.ana.open);
  s.ana.connect(s.ana.code());
  CHECK(s.ana.open);
  // It is all still there after a restart.
  Lines out;
  Handset own(s.t.people["Ana"].flash, s.t["Ana"], esp32s3_board, out.print());
  Neighbours again(s.t.people["Ana"].flash, s.t["Ana"], out.print());
  again.load();
  again.command("show");
  CHECK(again.on() && out.has("neighbour|") && out.has("|Ben"));
}

// Nothing is typed: a phone scans what the box shows, and friends' boxes do the rest.
static void with_a_scan() {
  Street s;
  s.t.w.tower->command("neighbours on");
  s.ana.ask("neighbours use 7k2m");
  s.ana.ask("neighbours use 7K2M4QXD9F3HT6WU");  // no U
  CHECK(!s.ana.house.neighbours.on());
  s.ana.ask("neighbours use 7K2M-4QXD-9F3H-T6WB");
  s.ben.ask("neighbours use 0123456789ABCDEF");
  CHECK(s.ana.house.neighbours.on() && s.ana.code() == "7K2M4QXD9F3HT6WB");
  s.ana.connect("7K2M4QXD9F3HT6WB");
  s.ben.connect("0123456789ABCDEF");
  CHECK(s.ana.open && s.ben.open);
  // The box learns who its radio is, for its friends.
  const Id me = permanent_id(s.t["Ana"].key());
  CHECK(s.ana.list.size() == 17 && std::equal(me.begin(), me.end(), s.ana.list.begin() + 1));
  // One side alone isn't enough.
  s.ana.befriend("Ben");
  s.ana.befriend("Ben");
  s.ana.befriend("Ana");  // not a neighbour of itself
  s.run(1);
  CHECK(s.t.count("Ana", "neighbour|") == 0 && s.ana.state("Ben") == int(Neighbours::State::silent) && s.ana.state("Ana") == -1);
  s.run(2);
  s.ben.befriend("Ana");
  s.run(12);  // at once, and not after a minute
  CHECK(s.ana.state("Ben") == int(Neighbours::State::ready) && s.ben.state("Ana") == int(Neighbours::State::ready));
  // Scanned again by mistake: the box stays. Another box's code: it goes.
  s.ana.ask("neighbours use 7K2M4QXD9F3HT6WB");
  CHECK(s.ana.open);
  // No longer friends.
  s.ben.befriend("Ana", false);
  s.run(3);
  CHECK(s.ben.state("Ana") == -1 && s.ana.state("Ben") == int(Neighbours::State::silent));
  // Nobody that this network knows, and broken ones.
  s.ana.give(HomeStep::friends, Bytes(17, 1));
  s.ana.give(HomeStep::friends, Bytes(16, 1));
  s.ana.give(HomeStep::friends, {});
  s.run(2);
  CHECK(s.ana.open && s.ana.list.size() > 17);
  s.ana.ask("neighbours use 0000000000000000");
  CHECK(!s.ana.open);
}

static void a_box_that_leaves() {
  Street s;
  s.agree();
  CHECK(s.ana.state("Ben") == int(Neighbours::State::ready));
  s.ben.leave();
  s.run(2);
  CHECK(s.ana.state("Ben") == int(Neighbours::State::silent));
  s.ben.connect(s.ben.code());
  s.run(8);
  CHECK(s.ana.state("Ben") == int(Neighbours::State::ready) && s.ben.state("Ana") == int(Neighbours::State::ready));
  // A radio that is switched off without a word is noticed too.
  s.t.away("Ben");
  s.ben.open = false;
  s.run(Neighbours::gone_after + 15);
  CHECK(s.ana.state("Ben") != int(Neighbours::State::ready));
  // And the radio notices a box that went silent.
  s.each = [&] {};
  s.ana.open = false;
  s.run(Household::silent_timeout + 2);
  CHECK(s.ana.ask("neighbours show")[0].rfind("neighbours|1|0|", 0) == 0);
}

static void messages_and_calls_first() {
  Street s;
  s.agree();
  s.t.w.tower->set_width(1);
  // A backup as fast as it can, and a call both ways: 17 packets a second of 250 bytes.
  size_t calls = 0;
  s.each = [&] {
    for (int i = 0; i < 17; i++) { s.ana.send("Ben", NeighbourStep::call, sound_of(150, 1)); calls++; }
    for (int i = 0; i < 60; i++) s.ana.send("Ben", NeighbourStep::rest, sound_of(1300, 2));
  };
  s.ben.got.clear();
  s.run(20);
  size_t call = 0, rest = 0;
  for (const auto& g : s.ben.got) (g[16] == uint8_t(NeighbourStep::call) ? call : rest) += g.size() - 17;
  CHECK(call >= calls * 150 * 9 / 10);              // the call came through
  CHECK(rest > 0 && 2 * rest <= 20 * 37500 / 4);    // and the backup got no more than a quarter of the time
  // While a message waits for somebody here, a backup on a narrow channel waits too.
  s.each = [&] { for (int i = 0; i < 20; i++) s.ana.send("Ben", NeighbourStep::rest, sound_of(1300, 2)); };
  s.run(2);
  s.ben.got.clear();
  s.t.w.air.lose = [&](const Air::Item& i) { return i.to == "Cam"; };
  CHECK(s.t["Ben"].send_text(permanent_id(s.t["Cam"].key()), "Are you home?"));
  s.run(4);
  s.ben.got.clear();
  s.run(5);
  CHECK(s.ben.bytes() == 0);
  s.t.w.air.lose = [](const Air::Item&) { return false; };
  s.run(8);
  CHECK(s.ben.bytes() > 0);
  CHECK(s.t.says("Cam").has("Are you home?"));
  // A wide channel takes ten times as much.
  s.t.w.tower->set_width(8);
  s.each = [&] { for (int i = 0; i < 60; i++) s.ana.send("Ben", NeighbourStep::rest, sound_of(1300, 2)); };
  s.run(2);
  s.ben.got.clear();
  s.run(10);
  CHECK(s.ben.bytes() > 10 * 30000 && 2 * s.ben.bytes() <= 10 * 362500 / 4);
}

// Nobody can take more by calling a backup a call.
static void a_false_call() {
  Street s;
  s.agree();
  s.t.w.tower->set_width(8);
  s.each = [&] { for (int i = 0; i < 100; i++) s.ana.send("Ben", NeighbourStep::call, sound_of(1300, 2)); };
  s.run(2);
  s.ben.got.clear();
  s.run(10);
  CHECK(s.ben.bytes() > 0 && 2 * s.ben.bytes() <= 10 * TowerNode::max_call_each);
}

static void emergencies_and_battery() {
  Street s;
  s.agree();
  s.t.w.tower->set_battery(40);
  s.ben.got.clear();
  s.ana.send("Ben", NeighbourStep::rest, {1, 2, 3});
  s.run(65);
  CHECK(s.ben.got.empty() && s.ana.state("Ben") == int(Neighbours::State::tower_rests));
  s.t.w.tower->set_battery(80);
  s.run(65);
  CHECK(s.ana.state("Ben") == int(Neighbours::State::ready));
  s.t.add("Eve", Level::admin);
  s.run(3);
  s.t["Eve"].command("emergency open");
  s.run(3);
  CHECK(s.t.w.tower->emergency_open());
  s.ana.send("Ben", NeighbourStep::call, {1, 2, 3});
  s.run(65);
  CHECK(s.ben.got.empty() && s.ana.state("Ben") == int(Neighbours::State::tower_rests));
  s.t["Eve"].command("emergency close");
  s.run(70);
  s.ana.send("Ben", NeighbourStep::call, {1, 2, 3});
  s.run(1);
  CHECK(s.ben.got.size() == 1);
}

// Each owner decides about their own tower, also when it is only on the way.
static void two_towers() {
  Street s;
  s.t.tower("Ridge");
  s.t.tower_at("Ridge").link_to("tower");
  s.t.move("Ben", "Ridge");
  s.t.away("Ben");
  s.run(40);
  s.t.back("Ben");
  s.run(45);
  s.agree();
  s.run(65);
  CHECK(s.ana.state("Ben") == int(Neighbours::State::tower_off));
  s.t.tower_at("Ridge").command("neighbours on");
  s.run(65);
  CHECK(s.ana.state("Ben") == int(Neighbours::State::ready));
  s.ana.send("Ben", NeighbourStep::call, {4, 5, 6});
  s.ben.send("Ana", NeighbourStep::rest, {7, 8, 9});
  s.run(1);
  CHECK(s.ben.got.size() == 1 && s.ana.got.size() == 1);
}

// What a changed radio could try.
static void forged() {
  Street s;
  s.agree();
  const Id ana = permanent_id(s.t["Ana"].key()), ben = permanent_id(s.t["Ben"].key()), cam = permanent_id(s.t["Cam"].key());
  s.ben.got.clear();
  // Cam isn't Ben's neighbour. Ben's box hears nothing of it.
  s.t["Cam"].send_neighbour(NeighbourStep::hello, ben, {1});
  s.t["Cam"].send_neighbour(NeighbourStep::rest, ben, {1, 2, 3});
  s.run(1);
  CHECK(s.ben.got.empty() && s.ben.state("Cam") == -1);
  // Only a tower may say sorry.
  s.t["Cam"].send_neighbour(NeighbourStep::sorry, ana, {2});
  s.run(1);
  CHECK(s.ana.state("Ben") == int(Neighbours::State::ready));
  // To nobody, and to themself.
  CHECK(s.t["Cam"].send_neighbour(NeighbourStep::hello, Id{}, {1}));
  CHECK(s.t["Cam"].send_neighbour(NeighbourStep::rest, cam, {1}));
  s.run(1);
  // A ban ends it.
  const auto n = make_notice(s.t.w.owner, Action::ban, ana, s.t.tag("Ana"), "test", 1, s.t.w.time());
  s.t.w.tower->command("notice " + to_hex(n->encode()));
  s.run(Neighbours::gone_after + 60);
  CHECK(s.ben.state("Ana") != int(Neighbours::State::ready));
  // Any bytes at all, from the WiFi.
  for (uint8_t seed = 0; seed < 200; seed++) {
    if (!s.ben.open) s.ben.connect(s.ben.code());
    s.ben.give(HomeStep(seed % 10), sound_of(size_t(seed) * 5, seed));
  }
}

int main() {
  if (!crypto_init()) return 1;
  everybody_has_to_agree();
  the_code();
  with_a_scan();
  a_box_that_leaves();
  messages_and_calls_first();
  a_false_call();
  emergencies_and_battery();
  two_towers();
  forged();
  std::printf("%d checks, %d failures\n", checks, failures);
  return failures != 0;
}
