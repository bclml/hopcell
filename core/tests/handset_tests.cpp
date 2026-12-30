// Pins, ready-made messages, MeshCore and the app's side of a radio.
#include <cstring>
#include "pretend.h"
#include "../../firmware/lora/program.h"

#include "hopcell/handset.h"
#include "hopcell/parts.h"

static Bytes hex(const char* s) { return *from_hex(s); }
static void le32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back(uint8_t(v >> (8 * i))); }
static uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

static void aes_known_values() {
  // From the standard itself: FIPS 197, appendices B and C.1.
  auto a16 = [](const char* s) { Arr<16> a; const Bytes b = hex(s); std::copy(b.begin(), b.end(), a.begin()); return a; };
  const char* const v[][3] = {{"2b7e151628aed2a6abf7158809cf4f3c", "3243f6a8885a308d313198a2e0370734", "3925841d02dc09fbdc118597196a0b32"},
                              {"000102030405060708090a0b0c0d0e0f", "00112233445566778899aabbccddeeff", "69c4e0d86a7b0430d8cdb78070b4c55a"}};
  for (const auto& x : v) {
    CHECK(mesh_crypto::aes128(a16(x[0]), a16(x[1]), false) == a16(x[2]));
    CHECK(mesh_crypto::aes128(a16(x[0]), a16(x[2]), true) == a16(x[1]));
  }
  Arr<32> k{1};
  for (size_t n : {1u, 15u, 16u, 17u, 160u}) {
    const Bytes plain(n, 7), locked = mesh_crypto::lock(k, plain);
    const auto open = mesh_crypto::unlock(k, locked.data(), locked.size());
    CHECK(open && std::equal(plain.begin(), plain.end(), open->begin()));
    Bytes bad = locked;
    bad.back() ^= 1;
    CHECK(!mesh_crypto::unlock(k, bad.data(), bad.size()));
  }
}

static void pins() {
  Devices d(esp32s3_board);
  CHECK(d.set("led 21") == "" && d.set("beeper 47") == "");
  CHECK(d.set("beeper 21") != "" && d.get("beeper")->pins[0] == 47);  // taken, so nothing changes
  CHECK(d.set("led 10") != "" && d.set("led 99") != "" && d.set("led") != "" && d.set("led x") != "" && d.set("toaster 1") != "");
  CHECK(d.set("switch 15 16 17") == "" && d.set("switch 15") != "" && d.set("switch 15 15") != "");
  CHECK(d.set("battery 21") != "" && d.set("battery 40") != "" && d.set("battery 1 300") == "" && d.get("battery")->option == 300);
  CHECK(d.set("bme280 8 9") == "" && d.set("ina219 8 9") == "" && d.set("sht31 9 8") != "" && d.set("sht31 38 39") != "");
  CHECK(d.set("mic 40 41 42") == "" && d.set("speaker 40 41 48") == "" && d.set("gps 48 18") != "");
  CHECK(d.set("led off") == "" && !d.get("led") && d.set("gps 21 18 38400") == "");
  Devices e(esp32s3_board);
  e.load(d.save());
  CHECK(e.save() == d.save() && e.all().size() == d.all().size());
  e.load(Bytes(200, '\n'));
  e.load(Bytes{'l', 'e', 'd', ' ', '1', '0', '\n', 0, 255, '\n'});
  CHECK(e.all().size() == d.all().size());
}

static void gps_and_battery() {
  Gps g;
  int news = 0;
  auto feed = [&](const std::string& body) {
    uint8_t sum = 0;
    for (char c : body) sum = uint8_t(sum ^ c);
    for (char c : "$" + body + "*" + to_hex(&sum, 1) + "\r\n") news += g.read(c);
  };
  feed("GPRMC,123519.00,A,4807.03800,N,01131.00000,E,022.4,084.4,230326,,,A");
  CHECK(news == 1 && g.lat == 48117300 && g.lon == 11516666 && g.time == 1774269319);
  feed("GNRMC,000000.00,A,3351.50000,S,15112.50000,W,,,290228,,,A");
  CHECK(news == 2 && g.lat == -33858333 && g.lon == -151208333 && g.time == 1835395200);
  feed("GPRMC,123519.00,V,,,,,,,230326,,,N");
  feed("GPRMC,,A,,,,,,,,,,N");
  for (char c : std::string("$GPRMC,123519.00,A,4807.03800,N,01131.00000,E,022.4,084.4,230326,,,A*00\r\n")) news += g.read(c);
  CHECK(news == 2 && g.have_place);
  feed("GPRMC,123519.00,A,,,,,022.4,084.4,230326,,,A");
  CHECK(news == 3 && !g.have_place);  // the time, and no place
  for (int i = 0; i < 20000; i++) { uint8_t c; random_bytes(&c, 1); g.read(char(c)); }
  for (bool iron : {false, true}) {
    int last = 0;
    for (int mv = 2000; mv < 4500; mv += 5) { const int p = battery_percent(mv, iron); CHECK(p >= last && p <= 100); last = p; }
    CHECK(last == 100 && battery_percent(2000, iron) == 0);
  }
  CHECK(battery_percent(3680, false) == 25 && battery_percent(3500, false) == 10);
}

static void lora_modem() {
  std::vector<Bytes> out;
  std::vector<std::pair<Bytes, int>> heard;
  LoraModem m([&](const Bytes& b) { out.push_back(b); }, [&](const Bytes& b, int s) { heard.push_back({b, s}); });
  const Bytes p{1, 0xC0, 0xDB, 0xDC, 9};
  m.send(p);
  m.tick(1);
  CHECK(out.size() == 3 && !m.working());  // settings only: nothing is sent before they are confirmed
  Bytes radio{0x8B};
  LoraSettings s;
  le32(radio, s.khz * 1000 + 30);
  le32(radio, s.bandwidth_hz);
  radio.push_back(s.spreading);
  radio.push_back(s.coding);
  Bytes wrong = radio;
  wrong[9] = 12;
  auto feed = [&](const Bytes& b) { for (uint8_t c : b) m.read(&c, 1); };
  feed(LoraModem::frame(6, wrong));
  CHECK(!m.working() && out.size() == 3);
  Bytes wide{0x8B};
  le32(wide, s.khz * 1000);
  le32(wide, 125000);  // same frequency, spreading and coding, wrong bandwidth
  wide.push_back(s.spreading);
  wide.push_back(s.coding);
  feed(LoraModem::frame(6, wide));
  CHECK(!m.working() && out.size() == 3);
  feed(LoraModem::frame(6, radio));
  CHECK(m.working() && out.size() == 4 && out[3] == hex("c00001dbdcdbdddc09c0"));
  m.send({5});
  CHECK(out.size() == 4);  // one at a time
  feed(LoraModem::frame(6, {0xF8, 1}));
  CHECK(out.size() == 5 && out[4] == LoraModem::frame(6, {0x0B}));  // checks the frequency first
  // It restarted, and is on another frequency: nothing is sent until that is put right.
  feed(LoraModem::frame(6, wrong));
  CHECK(out.size() == 5 && !m.working());
  m.tick(5);
  CHECK(out.size() == 8);
  feed(LoraModem::frame(6, radio));
  CHECK(out.size() == 9 && out[8] == LoraModem::frame(0, {5}));
  feed(LoraModem::frame(0, p));
  feed(LoraModem::frame(6, {0xF9, 0xF6, 0x90}));
  CHECK(heard.size() == 1 && heard[0].first == p && heard[0].second == -10);
  for (int i = 0; i < 20000; i++) { uint8_t c; random_bytes(&c, 1); m.read(&c, 1); }
  s.khz = 868000;
  CHECK(!s.allowed() && LoraSettings::decode(s.encode()).khz == 910525);
  s = {};
  s.power_dbm = 30;
  CHECK(!s.allowed());
  s = {4294967290u, 500000, 7, 5, 20};  // so big that the sum starts again from zero
  CHECK(!s.allowed());
}

// A LoRa board with the real program from firmware/lora, on flash that is only pretend.
struct LoraBoard {
  struct Flash {
    std::vector<uint8_t> all = std::vector<uint8_t>(0x100000, 0xFF);
    void read(uint32_t at, uint8_t* to, uint32_t n) { std::copy_n(all.begin() + long(at), n, to); }
    void write(uint32_t at, const uint8_t* from, uint32_t n) {
      CHECK(at >= NEXT_AT && at + n <= MARK_AT + PAGE);  // never over the program that runs
      std::copy_n(from, n, all.begin() + long(at));
    }
    void flush() {}
  } flash;
  struct Hash {
    Bytes b;
    void update(const uint8_t* p, size_t n) { b.insert(b.end(), p, p + n); }
    void done(uint8_t* to) { const auto h = sha256(b); std::copy(h.begin(), h.end(), to); }
  };
  uint32_t version = 1;
  bool knows = true;               // false: MeshCore's own modem
  uint32_t off_until = 0, now = 0;
  int restarts = 0, packets = 0;
  bool new_one_is_broken = false;  // it goes on, but still says the old version
  std::unique_ptr<ProgramTaker<Flash, Hash>> taker = std::make_unique<ProgramTaker<Flash, Hash>>(flash, version);

  std::vector<Bytes> hear(const Bytes& framed, const LoraSettings& s) {
    if (now < off_until) return {};
    Bytes f;
    for (size_t i = 1; i + 1 < framed.size(); i++) f.push_back(framed[i] != 0xDB ? framed[i] : framed[++i] == 0xDC ? 0xC0 : 0xDB);
    if (f[0] == 0) { packets++; return {LoraModem::frame(6, {0xF8, 1})}; }
    if (f[1] == 0x0B) {
      Bytes b{0x8B};
      le32(b, s.khz * 1000);
      le32(b, s.bandwidth_hz);
      b.push_back(s.spreading);
      b.push_back(s.coding);
      return {LoraModem::frame(6, b)};
    }
    if (f[1] != 0x60) return {};
    if (!knows) return {LoraModem::frame(6, {0xF1, 5})};
    Bytes out(9);
    out[0] = 0xE0;
    bool restart = false;
    if (!taker->take(f.data() + 2, f.size() - 2, out.data() + 1, restart)) return {};
    if (restart) boot();
    return {LoraModem::frame(6, out)};
  }
  // What start.c does. That is tested by itself, in firmware/lora/test_start.py.
  void boot() {
    restarts++;
    off_until = now + 15;
    struct mark m;
    std::memcpy(&m, &flash.all[MARK_AT], sizeof(m));
    CHECK(m.magic == MARK_MAGIC && m.check == crc_more(0, &flash.all[MARK_AT], 12) && m.crc == crc_more(0, &flash.all[NEXT_AT], m.size));
    std::copy_n(flash.all.begin() + NEXT_AT, PROGRAM_MAX, flash.all.begin() + PROGRAM_AT);
    if (!new_one_is_broken) version = 2;
    taker = std::make_unique<ProgramTaker<Flash, Hash>>(flash, version);
  }
};

static void lora_board_update() {
  const Bytes program = sound_of(40001, 5);
  BoardProgram p{2, uint32_t(program.size()), program.data(), sha256(program)};
  struct Wires {
    LoraBoard board;
    std::deque<Bytes> to, back;
    std::vector<std::string> said;
    LoraSettings s;
    uint32_t n = 1, now = 0, lose = 0;  // of 100
    LoraModem m{[this](const Bytes& b) { to.push_back(b); }, [](const Bytes&, int) {}};
    Wires(const BoardProgram& p) { m.on_board = [this](const std::string& x) { said.push_back(x); }; m.keep_updated(p); }
    bool lost() { return ((n = n * 1103515245 + 12345) >> 16) % 100 < lose; }
    void run(uint32_t seconds) {
      for (uint32_t i = 0; i < seconds; i++) {
        board.now = ++now;
        m.tick(now);
        for (int k = 0; k < 40 && !to.empty(); k++) {
          Bytes b = to.front();
          to.pop_front();
          if (lost() && b.size() > 60) b.erase(b.begin() + 20);  // one byte goes missing on the wire
          for (const Bytes& a : board.hear(b, s)) if (!lost()) m.read(a.data(), a.size());
        }
      }
    }
    bool holds(const Bytes& x) { return std::equal(x.begin(), x.end(), board.flash.all.begin() + PROGRAM_AT); }
  };
  {
    Wires w(p);
    w.run(3);
    CHECK(w.m.board().find("Getting version 2") == 0);
    // Packets don't wait for it.
    w.m.send({1, 2, 3});
    w.run(2);
    CHECK(w.board.packets == 1 && !w.board.restarts);
    // An emergency or a low battery: nothing is written until it is over.
    w.m.hold(true);
    w.run(100);
    CHECK(!w.board.restarts && w.m.working());
    w.m.hold(false);
    w.run(60);
    CHECK(w.board.restarts == 1 && w.holds(program) && w.m.board() == "Version 2" && w.m.working() && w.said.back() == "The LoRa board now has version 2.");
    w.m.send({1, 2, 3});
    w.run(5);
    CHECK(w.board.packets == 2);
    w.run(1000);
    CHECK(w.board.restarts == 1 && w.said.size() == 2);
  }
  {
    // Bad wires: it takes longer, and the program is still whole.
    Wires w(p);
    w.lose = 10;
    w.run(1500);
    CHECK(w.board.restarts == 1 && w.holds(program));
    w.lose = 0;
    w.run(60);
    CHECK(w.m.board() == "Version 2");
  }
  {
    // MeshCore's own modem says that it doesn't know this. It works as before.
    Wires w(p);
    w.board.knows = false;
    w.run(100);
    CHECK(w.m.board().find("Needs its new file once") == 0 && w.m.working());
    w.m.send({1});
    w.run(5);
    CHECK(w.board.packets == 1);
  }
  {
    // The board loses its power halfway: from the start again, and the old program was never touched.
    Wires w(p);
    w.run(4);
    w.board.taker = std::make_unique<ProgramTaker<LoraBoard::Flash, LoraBoard::Hash>>(w.board.flash, 1);
    w.run(20);
    CHECK(!w.board.restarts && w.board.flash.all[PROGRAM_AT] == 0xFF && w.m.board().find("Version 2 didn't go on") == 0);
    w.run(700);
    CHECK(w.board.restarts == 1 && w.holds(program));
  }
  {
    // A wrong hash is refused, and a program that doesn't say its new version isn't written for ever.
    BoardProgram bad = p;
    bad.hash[0] ^= 1;
    Wires w(bad);
    w.run(5000);
    CHECK(!w.board.restarts && w.board.flash.all[MARK_AT] == 0xFF);
    Wires x(p);
    x.board.new_one_is_broken = true;
    x.run(20000);
    CHECK(x.board.restarts == 3 && x.m.working());
  }
  {
    // Nothing older, and nothing at all when this firmware holds no program for it.
    Wires w(p);
    w.board.version = 3;
    w.board.taker = std::make_unique<ProgramTaker<LoraBoard::Flash, LoraBoard::Hash>>(w.board.flash, 3);
    w.run(50);
    CHECK(w.m.board() == "Version 3" && !w.board.restarts);
    Wires none(BoardProgram{});
    none.run(50);
    CHECK(none.m.board().empty() && none.m.working());
  }
  // Rubbish on the wires.
  LoraBoard b;
  for (int i = 0; i < 20000; i++) {
    uint8_t in[60], out[8], n;
    random_bytes(in, sizeof(in));
    random_bytes(&n, 1);
    in[0] = 'H'; in[1] = 'C'; in[2] &= 3;
    bool restart = false;
    b.taker->take(in, n % 61, out, restart);
    CHECK(!restart);
  }
}

// MeshCore radios around a repeater, which adds itself to the path like the real one.
struct MeshWorld {
  struct One {
    Flash flash;
    SigningKey key = SigningKey::generate();
    std::unique_ptr<Mesh> mesh;
    std::vector<std::string> texts, channel;
    std::vector<uint32_t> acks;
  };
  std::deque<std::pair<One*, Bytes>> air;
  std::vector<Bytes> seen;
  One a, b;
  bool repeater = true;
  Time now = today;
  MeshWorld() {
    for (One* o : {&a, &b}) {
      o->mesh = std::make_unique<Mesh>(o->flash, o->key, [this, o](const Bytes& p) { air.push_back({o, p}); }, [this] { return now; });
      o->mesh->load();
      o->mesh->on_text = [o](const MeshContact& c, uint32_t, const std::string& t, Mesh::Heard) { o->texts.push_back(c.name + ": " + t); };
      o->mesh->on_channel = [o](size_t, uint32_t, const std::string& t, Mesh::Heard) { o->channel.push_back(t); };
      o->mesh->on_ack = [o](uint32_t x) { o->acks.push_back(x); };
    }
  }
  void run() {
    while (!air.empty()) {
      auto [from, p] = air.front();
      air.pop_front();
      seen.push_back(p);
      One* to = from == &a ? &b : &a;
      if (repeater) {
        if ((p[0] & 3) == 1) { p[1]++; p.insert(p.begin() + 1 + p[1], 0x77); }        // flood: adds itself
        else if (p[1] && p[2] == 0x77) { p[1]--; p.erase(p.begin() + 2); }            // direct: removes itself
        from->mesh->receive(p);                                                       // it is heard by the sender too
      }
      to->mesh->receive(p);
      to->mesh->receive(p);
    }
  }
};

static void meshcore_texts() {
  MeshWorld w;
  w.air.push_back({&w.a, w.a.mesh->advert("Ana", true, 49100000, -123200000)});
  w.air.push_back({&w.b, w.b.mesh->advert("Ben", true)});
  w.run();
  CHECK(w.a.mesh->contacts().size() == 1 && w.b.mesh->contacts().size() == 1);
  CHECK(w.b.mesh->contacts()[0].name == "Ana" && w.b.mesh->contacts()[0].lat == 49100000);
  const auto s = w.a.mesh->send_text(w.b.key.pub, "hello", today);
  CHECK(s && s->flood);
  w.run();
  CHECK(w.b.texts == std::vector<std::string>{"Ana: hello"} && w.a.acks.size() >= 1 && w.a.acks[0] == s->ack);
  // Both now know the way, so the next ones don't flood the whole network.
  const auto r = w.b.mesh->send_text(w.a.key.pub, "hi", today + 1);
  CHECK(r && !r->flood);
  w.run();
  CHECK(w.a.texts == std::vector<std::string>{"Ben: hi"} && !w.b.acks.empty() && w.b.acks.back() == r->ack);
  // A second try is confirmed again but shown once.
  w.a.acks.clear();
  w.a.mesh->send_text(w.b.key.pub, "again", today + 2, 0);
  w.run();
  w.a.mesh->send_text(w.b.key.pub, "again", today + 2, 1);
  w.run();
  w.a.mesh->send_text(w.b.key.pub, "again", today + 2, 5);
  w.run();
  CHECK(w.b.texts.size() == 2 && w.a.acks.size() == 3);
  CHECK(w.a.mesh->send_channel(0, "Ana", "to all", today));
  w.run();
  CHECK(w.b.channel == std::vector<std::string>{"Ana: to all"} && w.a.channel.empty());
  for (const auto& p : w.seen) CHECK(p.size() <= 255);
  // Contacts and channels survive a restart.
  w.b.mesh->tick(100);
  w.b.mesh->tick(200);
  Mesh again(w.b.flash, w.b.key, [](const Bytes&) {}, [] { return today; });
  again.load();
  CHECK(again.contacts().size() == 1 && again.contacts()[0].path_len == 1 && again.channel(0).name == "Public");
  // Changed or random packets do nothing.
  const size_t texts = w.b.texts.size();
  for (const auto& p : w.seen)
    for (size_t i = 0; i < p.size() * 4; i++) {
      Bytes q = p;
      uint8_t r8;
      random_bytes(&r8, 1);
      q[i % q.size()] ^= uint8_t(r8 | 1);
      if (i % 3 == 0) q.resize(i % q.size());
      w.b.mesh->receive(q);
    }
  CHECK(w.b.texts.size() == texts && w.b.mesh->contacts().size() == 1);
}

struct App {
  std::unique_ptr<Handset> h;
  std::vector<Bytes> got;
  std::vector<std::string> lines;
  std::vector<std::pair<Signal, int>> signals;
  App(Town& t, const std::string& who) {
    h = std::make_unique<Handset>(t.people[who].flash, t[who], esp32s3_board, [this](const std::string& s) { lines.push_back(s); });
    h->to_app = [this](const Bytes& b) { CHECK(b.size() <= Handset::max_frame); got.push_back(b); };
    h->on_signal = [this](Signal s, int n) { signals.push_back({s, n}); };
    h->start();
    h->app_connected(true);
    ask({22, 9});
    ask({1, 0, 0, 0, 0, 0, 0, 0, 'x'});
  }
  Bytes ask(const Bytes& b) {
    got.clear();
    h->from_app(b);
    return got.empty() ? Bytes{} : got[0];
  }
  std::vector<Bytes> messages() {
    std::vector<Bytes> all;
    for (;;) {
      const Bytes b = ask({10});
      if (b.empty() || b[0] == 10) return all;
      all.push_back(b);
    }
  }
  bool has(uint8_t code) const { return std::any_of(got.begin(), got.end(), [&](const Bytes& b) { return b[0] == code; }); }
};
static Bytes text_frame(const PublicKey& to, const std::string& s, uint8_t attempt = 0, uint32_t stamp = today) {
  Bytes b{2, 0, attempt};
  le32(b, stamp);
  b.insert(b.end(), to.begin(), to.begin() + 6);
  b.insert(b.end(), s.begin(), s.end());
  return b;
}
static std::string tail(const Bytes& b, size_t at) { return std::string(b.begin() + long(at), b.end()); }

static void the_app_talks() {
  Town t({"Ana", "Ben"});
  App a(t, "Ana"), b(t, "Ben");
  t.w.air.run(5);
  const Bytes self = a.ask({1, 0, 0, 0, 0, 0, 0, 0});
  CHECK(self[0] == 5 && std::equal(self.begin() + 4, self.begin() + 36, t["Ana"].key().begin()) && tail(self, 58) == "Ana");
  CHECK(le32(&self[48]) == 910525);
  a.ask({4});
  CHECK(a.got.size() == 3 && a.got[0][0] == 2 && a.got[1][0] == 3 && a.got[1].size() == 148 && a.got[2][0] == 4);
  CHECK(std::equal(t["Ben"].key().begin(), t["Ben"].key().end(), a.got[1].begin() + 1));
  const Bytes sent = a.ask(text_frame(t["Ben"].key(), "from the app"));
  CHECK(sent[0] == 6 && sent.size() == 10);
  // The app tries again, but it goes once.
  CHECK(a.ask(text_frame(t["Ben"].key(), "from the app", 1)) == sent);
  a.got.clear();
  t.w.air.run(5);
  CHECK(a.has(0x82) && b.has(0x83));
  const auto m = b.messages();
  CHECK(m.size() == 1 && m[0][0] == 16 && tail(m[0], 16) == "from the app");
  CHECK(a.ask(text_frame(PublicKey{5}, "x"))[0] == 1 && a.ask(text_frame(t["Ben"].key(), std::string(134, 'x')))[0] == 1);
  // Channels: MeshCore's, then Winternet Public, then groups.
  CHECK(tail(a.ask({31, 0}), 2).substr(0, 6) == "Public" && tail(a.ask({31, 8}), 2).substr(0, 9) == "Winternet");
  a.h->command("group new Hikers");
  a.h->command("group add Hikers: Ben");
  t.w.air.run(5);
  CHECK(tail(a.ask({31, 9}), 2).substr(0, 6) == "Hikers" && tail(b.ask({31, 9}), 2).substr(0, 6) == "Hikers");
  Bytes c{3, 0, 9};
  le32(c, today);
  c.push_back('y');
  CHECK(a.ask(c)[0] == 0);
  c[2] = 8;
  CHECK(a.ask(c)[0] == 0);
  c[2] = 12;
  CHECK(a.ask(c)[0] == 1);
  t.w.air.run(5);
  const auto g = b.messages();
  CHECK(g.size() == 2 && g[0][4] == 9 && tail(g[0], 11) == "Ana: y" && g[1][4] == 8);
  // Rubbish.
  for (int i = 0; i < 20000; i++) {
    uint8_t n;
    random_bytes(&n, 1);
    Bytes r(n % 180);
    random_bytes(r.data(), r.size());
    if (!r.empty() && (r[0] == 19 || r[0] == 0xC1 || r[0] == 6 || r[0] == 8)) continue;
    if (r.size() > 1 && i % 2) r[0] = uint8_t(0xC0 + r[0] % 16);
    if (!r.empty() && r[0] == 0xC1) continue;
    a.h->from_app(r);
  }
}

static void the_app_sends_voice() {
  Town t({"Ana", "Ben"});
  App a(t, "Ana"), b(t, "Ben");
  t.w.air.run(5);
  a.ask({0xC0});
  b.ask({0xC0});
  CHECK(a.has(0xD0));
  a.h->lora_send = [](const Bytes&) { return true; };  // wired, but not answering
  a.got.clear();
  a.h->from_app({0xC0});
  CHECK(a.has(0xD0) && !(a.got[0][2] & 16));
  a.h->lora_works = [] { return true; };
  a.got.clear();
  a.h->from_app({0xC0});
  CHECK(a.has(0xD0) && (a.got[0][2] & 16));
  a.h->lora_send = nullptr;
  a.h->lora_works = nullptr;
  Bytes sound(3000);
  random_bytes(sound.data(), sound.size());
  Bytes s{0xC2, 1, 2, 3, 4, 5, 6, 7, 8, 0xFF};
  s.insert(s.end(), t["Ben"].key().begin(), t["Ben"].key().end());
  s.insert(s.end(), {1, 5, 0, 0, uint8_t(sound.size()), uint8_t(sound.size() >> 8), 0});
  CHECK(a.ask(s) == (Bytes{0xDF, 0xC2, 1}));
  a.got.clear();
  b.got.clear();
  for (size_t at = 0; at < sound.size(); at += 150) {
    Bytes d{0xC3};
    le32(d, uint32_t(at));
    d.insert(d.end(), sound.begin() + long(at), sound.begin() + long(std::min(sound.size(), at + 150)));
    a.h->from_app(d);
  }
  CHECK(a.has(0xD7));
  t.w.air.run(5);
  Bytes heard, start, hops;
  for (const auto& f : b.got) {
    if (f[0] == 0xE0 && start.empty()) hops = f;
    if (f[0] == 0xD2) start = f;
    if (f[0] == 0xD3) heard.insert(heard.end(), f.begin() + 13, f.end());
  }
  CHECK(heard == sound && start.size() == 53 && start[41] == 0xFF && start[43] == 5);
  CHECK(hops.size() == 10 && std::equal(hops.begin() + 1, hops.begin() + 9, start.begin() + 1) && hops[9] == 1);  // one tower
  Bytes played{0xC6};
  played.insert(played.end(), start.begin() + 1, start.begin() + 41);
  b.h->from_app(played);
  a.got.clear();
  t.w.air.run(5);
  CHECK(a.has(0xD4) && a.got.back().back() == uint8_t(Progress::played));
  s[9] = 0;  // there is no voice on MeshCore
  CHECK(a.ask(s) == (Bytes{0xDF, 0xC2, 0}));
}

static void the_app_sends_files() {
  Town t({"Ana", "Ben"});
  App a(t, "Ana"), b(t, "Ben");
  t.w.air.run(5);
  a.ask({0xC0});
  Bytes content(max_file);
  random_bytes(content.data(), content.size());
  auto start = [&](size_t size, const std::string& name, uint8_t place = 0xFF) {
    Bytes s{0xCC, 1, 2, 3, 4, 5, 6, 7, 8, place};
    s.insert(s.end(), t["Ben"].key().begin(), t["Ben"].key().end());
    s.insert(s.end(), {uint8_t(size), uint8_t(size >> 8), uint8_t(size >> 16)});
    s.insert(s.end(), name.begin(), name.end());
    return s;
  };
  const Bytes no{0xDF, 0xCC, 0}, yes{0xDF, 0xCC, 1};
  CHECK(a.ask(start(content.size() + 1, "a")) == no && a.ask(start(0, "a")) == no && a.ask(start(9, "")) == no && a.ask(start(9, "../a")) == no);
  CHECK(a.ask(start(9, "a", 0)) == no && a.ask(start(9, "a", Handset::public_channel)) == no && a.ask(start(9, "a", Handset::first_group)) == no);
  CHECK(a.ask(start(content.size(), "photo.jpg")) == yes);
  a.got.clear();
  b.got.clear();
  for (size_t at = 0; at < content.size(); at += 150) {
    Bytes d{0xCD};
    le32(d, uint32_t(at));
    d.insert(d.end(), content.begin() + long(at), content.begin() + long(std::min(content.size(), at + 150)));
    a.h->from_app(d);
  }
  CHECK(a.has(0xD7) && Bytes(a.got.back().begin() + 9, a.got.back().end()) != Bytes(8));
  t.w.air.run(10);
  // Ben's app was closed. It is offered when it opens.
  CHECK(!b.has(0xDD));
  b.got.clear();
  b.h->from_app({0xC0});
  CHECK(b.has(0xDD));
  if (!b.has(0xDD)) return;
  const Bytes o = b.got.back();
  CHECK(o[0] == 0xDD && o[41] == 0xFF && le32(&o[46]) == content.size() && std::string(o.begin() + 50, o.end()) == "photo.jpg" && o.size() <= Handset::max_frame);
  Bytes got;
  int asked = 0;
  while (got.size() < content.size() && ++asked < 1000) {
    Bytes w{0xC9};
    w.insert(w.end(), o.begin() + 1, o.begin() + 9);
    le32(w, uint32_t(got.size()));
    w.push_back(16);
    b.got.clear();
    b.h->from_app(w);
    CHECK(b.got.size() <= 16);
    for (const auto& f : b.got) {
      CHECK(f[0] == 0xDE && le32(&f[9]) == got.size() && f.size() <= Handset::max_frame);
      got.insert(got.end(), f.begin() + 13, f.end());
    }
  }
  CHECK(got == content);
  a.got.clear();
  t.w.air.run(5);
  CHECK(!a.has(0xD4));  // not delivered until Ben's app says so
  Bytes all{0xC9};
  all.insert(all.end(), o.begin() + 1, o.begin() + 9);
  CHECK(b.ask(all) == (Bytes{0xDF, 0xC9, 1}) && b.ask(all) == (Bytes{0xDF, 0xC9, 0}));
  t.w.air.run(5);
  bool delivered = false;
  for (const auto& f : a.got) delivered |= f[0] == 0xD4 && f.back() == uint8_t(Progress::delivered);
  CHECK(delivered);
}

static void voice_waits_for_the_phone() {
  Town t({"Ana", "Ben"});
  App a(t, "Ana"), b(t, "Ben");
  t.w.air.run(5);
  a.ask({0xC0});
  auto send = [&](uint8_t fill) {
    CHECK(t["Ana"].send_voice(permanent_id(t["Ben"].key()), Codec::opus, 5, Bytes(3000, fill)));
    t.w.air.run(8);
  };
  auto delivered = [&] { return std::count_if(a.got.begin(), a.got.end(), [](const Bytes& f) { return f[0] == 0xD4 && f.back() == uint8_t(Progress::delivered); }); };
  auto starts = [&] { std::vector<Bytes> s; for (const auto& f : b.got) if (f[0] == 0xD2) s.push_back(f); return s; };
  auto saved = [&](const Bytes& start) { Bytes s{0xCE}; s.insert(s.end(), start.begin() + 1, start.begin() + 9); return s; };
  // Ben's app is closed. Nothing is lost, and Ana isn't told that he has it.
  b.h->app_connected(false);
  a.got.clear();
  b.got.clear();
  send(1);
  send(2);
  CHECK(!delivered() && starts().empty());
  // It opens. They come one at a time, and without the note for other apps.
  b.h->app_connected(true);
  b.h->from_app({0xC0});
  CHECK(starts().size() == 1);
  if (starts().empty()) return;
  const Bytes one = starts()[0];
  CHECK(b.messages().empty());
  // The phone goes away halfway, so the same one comes again.
  b.h->app_connected(false);
  b.h->app_connected(true);
  b.got.clear();
  b.h->from_app({0xC0});
  CHECK(starts().size() == 1 && starts()[0] == one);
  t.w.air.run(5);
  CHECK(!delivered());
  b.got.clear();
  b.h->from_app(saved(one));
  CHECK(b.has(0xDF) && starts().size() == 1 && starts()[0] != one);
  t.w.air.run(5);
  CHECK(delivered() == 1);
  CHECK(b.ask(saved(one)) == (Bytes{0xDF, 0xCE, 0}));
  // An app that never answers is not sent the same one for ever.
  b.got.clear();
  for (int i = 0; i < 400; i++) { t.w.air.run(1); b.h->tick(t.w.air.seconds); }
  CHECK(starts().size() == 2);
  b.h->from_app({0xC0});
  b.h->from_app(saved(starts().back()));
  t.w.air.run(5);
  CHECK(delivered() == 2);
  b.got.clear();
  b.h->from_app({0xC0});
  CHECK(starts().empty());
  // The radio's own speaker played it: that counts, and the phone still gets it.
  b.h->on_sound = [](const Incoming&) { return true; };
  send(3);
  CHECK(delivered() == 3 && starts().size() == 1);
  // A full memory drops the oldest, and Public before private.
  b.h->on_sound = nullptr;
  b.h->app_connected(false);
  b.h->set_memory(7000);
  send(4);
  CHECK(t["Ana"].send_voice(to_everyone, Codec::opus, 5, Bytes(3000, 5)));
  t.w.air.run(8);
  b.h->app_connected(true);
  b.got.clear();
  b.h->from_app({0xC0});
  for (int i = 0; i < 5 && !starts().empty(); i++) b.h->from_app(saved(starts().back()));
  CHECK(starts().size() == 2 && starts()[0][41] == 0xFF && starts()[1][41] == 0xFF);
}

static void help_over_lora() {
  Town t({"Ana"});
  t.add("Ben", Level::admin);
  auto before = std::make_unique<App>(t, "Ana");
  App b(t, "Ben");
  t.w.air.run(700);  // the list of people comes
  std::vector<Bytes> air;
  b.h->lora_send = [&](const Bytes&) { return true; };
  // Ana's radio restarts out of reach of every tower. It still knows who the admin is.
  t.away("tower");
  before.reset();
  t.boot("Ana");
  App a(t, "Ana");
  a.h->lora_send = [&](const Bytes& p) { air.push_back(p); return true; };
  bool works = false;
  a.h->lora_works = [&] { return works; };
  auto wait = [&](int n) { for (int i = 0; i < n; i++) { t.w.air.run(1); a.h->tick(t.w.air.seconds); } };
  wait(1);
  a.lines.clear();
  a.h->command("emergency 49.10000, -123.20000");
  wait(60);
  CHECK(air.empty());  // LoRa isn't working yet. The tries are not wasted
  CHECK(std::none_of(a.lines.begin(), a.lines.end(), [](const std::string& s) { return s.find("over LoRa") != std::string::npos; }));
  works = true;
  a.h->command("emergency 49.10000, -123.20000");
  CHECK(std::count(a.lines.begin(), a.lines.end(), "Calling for help over LoRa too: 1 admin.") == 1);
  wait(1);
  CHECK(air.size() == 2);  // who she is, then the message
  const std::string place = "49.1";
  for (const auto& p : air) CHECK(std::search(p.begin(), p.end(), place.begin(), place.end()) == p.end());
  // Nobody answers, so it is tried 5 times and no more.
  wait(400);
  CHECK(air.size() == 7);
  // Pressed again, and this time Ben hears it.
  air.clear();
  a.h->command("emergency 49.10000, -123.20000");
  wait(1);
  std::vector<Bytes> back;
  b.h->lora_send = [&](const Bytes& p) { back.push_back(p); return true; };
  b.signals.clear();
  b.messages();
  for (const auto& p : air) b.h->mesh.receive(p);
  const auto got = b.messages();
  CHECK(got.size() == 1 && tail(got[0], 16) == "*** EMERGENCY. Ana needs help. At 49.10000, -123.20000");
  CHECK(!b.signals.empty() && b.signals[0].first == Signal::emergency);
  air.clear();
  a.lines.clear();
  for (const auto& p : back) a.h->mesh.receive(p);
  CHECK(std::count(a.lines.begin(), a.lines.end(), "Your call for help reached Ben over LoRa.") == 1);
  air.clear();
  wait(200);
  CHECK(air.empty());  // answered, so it stops
  // The radio's own button says only what GPS measured in the last 15 minutes, and how old that is.
  b.h->lora_send = [&](const Bytes&) { return true; };
  auto pressed = [&] {
    air.clear();
    b.messages();
    a.h->emergency_held();
    wait(3);
    for (const auto& p : air) b.h->mesh.receive(p);
    const auto m = b.messages();
    return m.empty() ? std::string() : tail(m[0], 16);
  };
  const std::string start = "*** EMERGENCY. Ana needs help. ";
  a.ask(Bytes{14, 0x40, 0x31, 0xED, 0x02, 0xC0, 0x20, 0xA8, 0xF8});  // the place its owner chose isn't one
  CHECK(pressed() == start + "No location available. No GPS lock.");
  a.h->measured(49100000, -123200000);
  CHECK(pressed() == start + "At 49.10000, -123.20000. Last GPS lock: under 1 min ago");
  wait(9 * 60);
  CHECK(pressed() == start + "At 49.10000, -123.20000. Last GPS lock: 9 min ago");
  wait(6 * 60);
  CHECK(pressed() == start + "No location available. Last GPS lock: 15 min ago");
  // A radio with no GPS says where the phone measured it, how exact, and how old.
  auto phone = [&](int32_t lat, int32_t lon, uint32_t metres, uint32_t ago) {
    Bytes f{0xCF};
    for (const uint32_t v : {uint32_t(lat), uint32_t(lon)}) for (int i = 0; i < 4; i++) f.push_back(uint8_t(v >> 8 * i));
    for (const uint32_t v : {metres, ago}) { f.push_back(uint8_t(v)); f.push_back(uint8_t(v >> 8)); }
    a.h->from_app(f);
  };
  phone(49200000, -123300000, 12, 125);
  CHECK(pressed() == start + "At 49.20000, -123.30000, within 12 m. Last GPS lock: 2 min ago");
  phone(95000000, 0, 12, 0);  // not a place
  CHECK(pressed().find("49.20000") != std::string::npos);
  a.h->from_app({0xCF});  // the phone's GPS was turned off
  CHECK(pressed() == start + "No location available. No GPS lock.");
  phone(-49123450, -123123450, 65000, 0);
  const std::string longest = pressed();
  CHECK(longest == start + "At -49.12345, -123.12345, within 9999 m. Last GPS lock: under 1 min ago");
  CHECK(longest.size() + 21 <= hopcell::max_text);  // with a name of 24 letters
  phone(49200000, -123300000, 12, 15 * 60);
  CHECK(pressed() == start + "No location available. Last GPS lock: 15 min ago");
  // Its own GPS always comes first.
  a.h->measured(49100000, -123200000);
  a.h->from_app({0xCF});
  CHECK(a.h->devices.set("gps 15 16").empty());
  phone(49200000, -123300000, 12, 0);
  CHECK(pressed() == start + "At 49.10000, -123.20000. Last GPS lock: under 1 min ago");
}

// Adverts say where a radio is only if its owner wants that.
// An SOS over LoRa reaches every admin, however many, and doesn't fill the flash or the contacts.
static void help_reaches_every_admin() {
  constexpr int many = 40;
  Town t({"Ana"});
  auto before = std::make_unique<App>(t, "Ana");
  auto wait = [&](App& a, int n) { for (int i = 0; i < n; i++) { t.w.air.run(1); a.h->tick(t.w.air.seconds); } };
  before->h->lora_send = [](const Bytes&) { return true; };
  // In two groups, as a tower has at most 32 radios connected at once.
  for (int i = 0; i < many; i++) {
    if (i == many / 2) for (int j = 0; j < i; j++) { wait(*before, 1); t.away("Admin " + std::to_string(j)); }
    if (i == many / 2) wait(*before, 60);
    t.add("Admin " + std::to_string(i), Level::admin);
    before->h->tick(t.w.air.seconds);
  }
  wait(*before, 100);
  const int writes = t.people["Ana"].flash.writes["admins"];
  CHECK(writes >= 2 && writes <= 12);  // not one for each
  wait(*before, 3000);
  CHECK(t.people["Ana"].flash.writes["admins"] == writes);
  // Restarted out of reach of every tower, it still knows all of them.
  t.away("tower");
  before.reset();
  t.boot("Ana");
  App a(t, "Ana");
  std::vector<Bytes> air;
  std::vector<uint32_t> at;
  a.h->lora_send = [&](const Bytes& p) { if (Mesh::text_for(p)) { air.push_back(p); at.push_back(t.w.air.seconds); } return true; };
  const size_t contacts = a.h->mesh.contacts().size();
  wait(a, 1);
  a.lines.clear();
  a.h->command("emergency 49.10000, -123.20000");
  CHECK(std::count(a.lines.begin(), a.lines.end(), "Calling for help over LoRa too: 40 admins.") == 1);
  // The first round reaches each of them once, before anybody gets a second one.
  while (air.size() < size_t(many)) wait(a, 1);
  std::multiset<uint8_t> called, all;
  for (const auto& p : air) called.insert(*Mesh::text_for(p));
  for (int i = 0; i < many; i++) all.insert(t["Admin " + std::to_string(i)].key()[0]);
  CHECK(called == all);
  CHECK(at[7] - at[0] == 14 && at[39] - at[7] == 160);  // the first ones quickly, then with room for others
  CHECK(a.h->mesh.contacts().size() == contacts);       // nobody was pushed out of the person's own list
  // The last one hears it and answers, though it is no contact. It isn't called again, the others are.
  App b(t, "Admin 39");
  std::vector<Bytes> back;
  b.h->lora_send = [&](const Bytes& p) { back.push_back(p); return true; };
  b.h->mesh.receive(a.h->mesh.advert("Ana", true));
  for (const auto& p : air) b.h->mesh.receive(p);
  CHECK(b.messages().size() == 1);
  a.lines.clear();
  for (const auto& p : back) a.h->mesh.receive(p);
  CHECK(std::count(a.lines.begin(), a.lines.end(), "Your call for help reached Admin 39 over LoRa.") == 1);
  CHECK(a.h->mesh.contacts().size() == contacts);
  // What they write back arrives, and makes them a contact.
  back.clear();
  a.messages();
  CHECK(b.h->mesh.send_text(*b.h->mesh.find(t["Ana"].key().data(), 32), "On my way", today).has_value());
  for (const auto& p : back) a.h->mesh.receive(p);
  const auto got = a.messages();
  CHECK(got.size() == 1 && tail(got[0], 16) == "On my way");
  CHECK(a.h->mesh.contacts().size() == contacts + 1);
  // Pressed again halfway through a round: those who weren't called yet come first.
  a.h->command("emergency");
  air.clear();
  while (air.size() < 10) wait(a, 1);
  std::multiset<uint8_t> early;
  for (const auto& p : air) early.insert(*Mesh::text_for(p));
  a.h->command("emergency");
  air.clear();
  while (air.size() < size_t(many - 10)) wait(a, 1);
  for (const auto& p : air) early.insert(*Mesh::text_for(p));
  CHECK(early == all);
  // Nobody answers: 5 times each, and then it's quiet.
  a.h->command("emergency");
  air.clear();
  wait(a, 2000);
  CHECK(air.size() == size_t(many) * 5);
}

// The list as firmware 2026.12.27-1 saved it, with whole keys, is still read.
static void the_old_list_of_admins() {
  Town t({"Ana"});
  t.add("Ben", Level::admin);
  { App a(t, "Ana"); t.w.air.run(700); }
  Writer w;
  for (const auto& p : t["Ana"].people()) if (p.second.pass.level == Level::admin) w.blob(p.second.encode());
  CHECK(!w.out.empty());
  t.people["Ana"].flash.put("admins", w.out);
  t.away("tower");
  t.boot("Ana");
  App a(t, "Ana");
  a.h->lora_send = [](const Bytes&) { return true; };
  a.lines.clear();
  a.h->command("emergency");
  CHECK(std::count(a.lines.begin(), a.lines.end(), "Calling for help over LoRa too: 1 admin.") == 1);
}

static void a_guessed_code() {
  Town t({"Ana"});
  App a(t, "Ana");
  a.h->guessed(765432);
  CHECK(a.h->pin_code == 765432);
  for (const auto& l : a.lines) CHECK(l.find("765432") == std::string::npos);
  App again(t, "Ana");
  CHECK(again.h->pin_code == 765432);
}

static void place_in_adverts() {
  Town t({"Ana", "Ben"});
  auto a = std::make_unique<App>(t, "Ana");
  App b(t, "Ben");
  std::vector<Bytes> air;
  auto sent = [&](const Bytes& ask) {
    a->h->lora_send = [&](const Bytes& p) { air.push_back(p); return true; };
    air.clear();
    const Bytes said = a->ask(ask);
    const Bytes p = air.empty() ? Bytes(said.begin() + 1, said.end()) : air[0];
    b.h->mesh.receive(p);
    Bytes place;
    for (int32_t v : {49100000, -123200000}) for (int i = 0; i < 4; i++) place.push_back(uint8_t(uint32_t(v) >> 8 * i));
    return std::search(p.begin(), p.end(), place.begin(), place.end()) != p.end();
  };
  a->ask(Bytes{14, 0xE0, 0x36, 0xED, 0x02, 0x00, 0x1E, 0xA8, 0xF8});
  const Bytes hello{1, 0, 0, 0, 0, 0, 0, 0, 'x'};
  a->h->measured(49100000, -123200000);
  CHECK(a->ask(hello)[45] == 0 && !sent({7, 1}) && !sent({17}));
  CHECK(a->ask({38, 0, 0, 1, 0})[0] == 0);
  CHECK(a->ask(hello)[45] == 1 && sent({7, 1}) && sent({7, 0}) && sent({17}));
  // The one it sends by itself too, and it remembers.
  a.reset();
  a = std::make_unique<App>(t, "Ana");
  CHECK(a->h->shares_place() && !sent({7, 1}));  // no place yet, so none to say
  a->h->measured(49100000, -123200000);
  CHECK(sent({7, 1}));
  a->ask({38, 0, 0, 0, 0});
  CHECK(!a->h->shares_place() && !sent({7, 1}));
}

// What a hub on the USB cable uses, and how people show up in each other's contacts.
static void packets_and_names() {
  Town t({"Ana", "Ben"});
  App a(t, "Ana"), b(t, "Ben");
  uint32_t clock = 1000;
  auto wait = [&](uint32_t s) { for (uint32_t i = 0; i < s; i++) { clock++; a.h->tick(clock); if (i % 60 == 0) t.w.air.run(1); } t.w.air.run(5); };
  auto said = [&](App& x, const std::string& s) { return std::count(x.lines.begin(), x.lines.end(), s); };
  auto packets = [&] { std::vector<Bytes> v; for (const auto& l : b.lines) if (l.rfind("packet ", 0) == 0) v.push_back(*from_hex(l.substr(7))); return v; };
  t.w.air.run(5);
  b.h->command("packets");
  CHECK(said(b, "Use: packets on, or packets off.") == 1);
  b.h->command("packets on");
  CHECK(said(b, "Packets are on.") == 1);
  a.ask(Bytes{14, 0x40, 0x31, 0xED, 0x02, 0xC0, 0x20, 0xA8, 0xF8});  // the app knows where she is
  wait(80);
  CHECK(packets().size() == 1);  // once, and without her place
  if (packets().size() == 1) CHECK(packets()[0].size() == a.h->mesh.advert("Ana", true).size());
  const auto& c = b.h->mesh.contacts();
  CHECK(std::count_if(c.begin(), c.end(), [](const MeshContact& m) { return m.name == "Ana" && !m.lat && !m.lon; }) == 1);
  wait(11 * 3600);
  CHECK(packets().size() == 1);
  wait(2 * 3600);
  CHECK(packets().size() == 2);
  const std::string p = to_hex(a.h->mesh.advert("Ana", false));
  a.h->command("packet " + p);
  CHECK(said(a, "Packet sent.") == 1);
  t.w.air.run(5);
  CHECK(said(b, "packet " + p) == 1);
  for (const char* bad : {"packet", "packet zz", "packet 1"}) a.h->command(bad);
  a.h->command("packet " + to_hex(Bytes(256)));
  CHECK(said(a, "Not a packet.") == 4);
  b.h->command("packets off");
  const size_t before = packets().size();
  a.h->command("packet " + p);
  t.w.air.run(5);
  CHECK(said(b, "Packets are off.") == 1 && packets().size() == before);
}

static void group_names() {
  Town t({"Ana"});
  auto& ana = *t.people["Ana"].radio;
  for (const char* bad : {"Public - not private", "PUBLIC", " [Public]", "Private", "Emergency 2"}) CHECK(!ana.add_group(Group::create(bad)));
  CHECK(ana.add_group(Group::create("Family")) && ana.add_group(Group::create("Republic")));
}

static void bars_and_registration() {
  Town t({"Ana"});
  App a(t, "Ana");
  t.w.air.run(5);
  auto meter = [&] {
    a.ask({0xC0});
    for (const auto& b : a.got) if (b[0] == 0xDB) return b;
    return Bytes(9);
  };
  const PublicKey tower = t.w.tower->key();
  CHECK(meter() == (Bytes{0xDB, 0, 1, 1, 1, 0, tower[0], tower[1], tower[2]}));
  a.h->tick(100);
  a.h->saw(Method::halow, "linked", "Hill", -70, 127, 100);
  CHECK(meter()[4] == 4 && int8_t(meter()[5]) == -70);
  // Out of range: still has a key, and shows the LoRa it hears.
  t.away("tower");
  t.w.air.run(60);
  CHECK(meter()[1] == uint8_t(Registration::no_tower) && meter()[2] == 1 && meter()[4] == 0 && meter()[6] == 0);
  a.h->saw(Method::lora, "77", "", -100, 36, 100);
  CHECK(meter()[3] == 2 && meter()[4] == 5);
  // The nearest tower, by the last time it was heard. Another person's radio doesn't count.
  a.h->saw(Method::lora, "77", "", -110, 0, 110);
  CHECK(meter()[4] == 3);
  a.h->saw(Method::lora, "88", "", -90, 20, 111);
  CHECK(meter()[4] == 4);
  a.h->saw(Method::lora, "99", "Ben", -60, 40, 112, false);
  CHECK(meter()[4] == 4);
  a.h->tick(300);
  a.h->saw(Method::lora, "77", "", -118, -30, 300);  // the other one is out of hearing now
  a.got.clear();
  a.h->tick(301);  // told at once, unasked
  CHECK(std::count_if(a.got.begin(), a.got.end(), [](const Bytes& b) { return b[0] == 0xDB && b[4] == 1; }) == 1);
  a.h->tick(2000);
  CHECK(meter()[4] == 1);
  a.h->tick(2200);
  CHECK(meter()[4] == 0);

  // A new radio is told what is missing, one thing at a time.
  Flash flash;
  Lines said;
  std::vector<Bytes> sent;
  RadioNode n(flash, HardwareId{9}, canada::halow_radios[0], "all", [&](const Peer&, const Bytes& b) { sent.push_back(b); }, [&](const std::string& s) { said.all.push_back(s); });
  CHECK(n.start() && n.registration() == Registration::label);
  n.command(std::string("label ") + canada::halow_radios[0].certification);
  CHECK(n.registration() == Registration::no_network);
  n.command("owner " + to_hex(t.w.owner.key.pub.data(), 32));
  CHECK(n.registration() == Registration::no_name);
  n.command("name Dan");
  CHECK(n.registration() == Registration::no_time && !n.has_key());
  n.command("time " + std::to_string(today));
  CHECK(n.registration() == Registration::no_tower);
  n.command("join");
  n.tick(1);
  CHECK(!sent.empty() && said.has("Your code is"));
}

static void ready_messages() {
  Town t({"Ana", "Ben"});
  App a(t, "Ana");
  t.w.air.run(5);
  a.h->command("group new Hikers");
  a.h->command("message 1 Ben: On my way");
  a.h->command("message 2 Hikers: Need water");
  a.h->command("message 3 Public: Hello");
  a.h->command("message 5 mesh Public: Over LoRa");
  a.h->command("message 6 Nobody: x");
  a.h->command("message 17 Ben: x");
  const auto& r = a.h->ready();
  CHECK(r[0].to.type == Place::person && r[1].to.type == Place::group && r[2].to.type == Place::everyone && r[4].to.type == Place::mesh_channel && r[5].to.type == Place::none);
  a.h->send_selected();
  t.w.air.run(3);
  CHECK(t.count("Ben", "On my way") == 1);
  a.h->turned_to(2);
  CHECK(a.signals.back() == std::make_pair(Signal::selected, 3));
  a.h->send_selected();
  t.w.air.run(3);
  CHECK(t.count("Ben", "[Public - not private] Ana: Hello") == 1);
  a.h->turned_by(1);
  CHECK(a.h->selected() == 4);  // skips empty ones
  std::vector<Bytes> lora;
  a.h->lora_send = [&](const Bytes& b) { lora.push_back(b); return true; };
  a.h->send_selected();
  CHECK(lora.size() == 1 && (lora[0][0] >> 2) == 5);
  a.h->turned_by(1);
  CHECK(a.h->selected() == 0);
  a.h->turned_by(-1);
  CHECK(a.h->selected() == 4);
  // Edited, then removed, and kept after a restart.
  a.h->command("message 1 Public: Changed");
  a.h->command("message 2 off");
  a.h->command("device led 21");
  App again(t, "Ana");
  CHECK(again.h->ready()[0].text == "Changed" && again.h->ready()[0].to.type == Place::everyone && again.h->ready()[1].to.type == Place::none);
  CHECK(again.h->devices.get("led") && again.h->pin_code == a.h->pin_code && a.h->pin_code >= 100000);
  again.h->command("message 3 Public: Water!");
  again.h->command("device contact 38 3");
  again.h->contact_closed();
  t.w.air.run(3);
  CHECK(t.count("Ben", "Water!") == 1);
  t.people["Ana"].flash.data["ready"] = Bytes(40, 9);
  App damaged(t, "Ana");
  CHECK(damaged.h->ready().size() == Handset::max_ready);
}

static void falls_back_to_lora() {
  Town t({"Ana", "Ben"});
  App a(t, "Ana"), b(t, "Ben");
  t.w.air.run(5);
  std::deque<std::pair<App*, Bytes>> lora;
  a.h->lora_send = [&](const Bytes& p) { lora.push_back({&b, p}); return true; };
  b.h->lora_send = [&](const Bytes& p) { lora.push_back({&a, p}); return true; };
  auto run = [&] {
    while (!lora.empty()) { const auto x = lora.front(); lora.pop_front(); x.first->h->mesh.receive(x.second); }
  };
  b.ask({7, 1});
  a.ask({7, 1});
  run();
  a.ask({4});
  CHECK(a.got.size() == 3);  // the same person on both networks is one contact
  t.away("tower");
  t.w.air.run(60);
  a.got.clear();
  const Bytes s = a.ask(text_frame(t["Ben"].key(), "over LoRa"));
  run();
  CHECK(!s.empty() && a.has(6) && a.has(0x82));
  const auto m = b.messages();
  CHECK(m.size() == 1 && tail(m[0], 16) == "over LoRa");
}

// A board says what it lacks before it becomes a tower or a radio.
static void parts_for_a_job() {
  int saved = -1;  // 1: tower, 0: radio
  PartsSeen p;
  const auto role = [&](const std::string& s) { saved = -1; return change_role(s, false, p, [&](bool t) { saved = t; }); };
  const auto has = [](const std::vector<std::string>& v, const std::string& start) {
    return std::count_if(v.begin(), v.end(), [&](const std::string& l) { return l.rfind(start, 0) == 0; });
  };
  // Nothing on it: nothing changes, unless its owner insists. Looking never changes anything.
  auto said = role("tower");
  CHECK(saved == -1 && has(said, "MISSING: ") == 2 && has(said, "MISSING: HaLow module. ") == 1 && has(said, "MISSING: LoRa board. ") == 1);
  CHECK(has(said, "OPTIONAL: Battery meter. ") == 1 && has(said, "OPTIONAL: Microphone") == 0 && said.back() == "Nothing changed. Add what is missing, or type: role tower anyway");
  said = role("tower check");
  CHECK(saved == -1 && has(said, "MISSING: ") == 2 && has(said, "Nothing changed") == 0);
  role("tower anyway");
  CHECK(saved == 1);
  role("radio anyway");
  CHECK(saved == 0);
  // One needed part is not enough, and pins alone don't prove that it works.
  p.halow = Seen::works;
  for (const Seen s : {Seen::silent, Seen::not_yet, Seen::not_set_up}) {
    p.lora = s;
    said = role("tower");
    CHECK(saved == -1 && has(said, "OK: HaLow module") == 1 && has(said, "MISSING: LoRa board") == 1);
  }
  p.halow = Seen::locked;
  p.lora = Seen::works;
  CHECK(has(role("radio"), "MISSING: HaLow module. Not confirmed") == 1 && saved == -1);
  // What is only good to have doesn't stop it, and is still told.
  p.halow = Seen::works;
  said = role("radio");
  CHECK(saved == 0 && has(said, "MISSING") == 0 && has(said, "OPTIONAL: ") == 6);
  p.mic = p.speaker = p.emergency = Seen::chosen;
  p.gps = p.battery = p.memory = Seen::works;
  said = role("radio");
  CHECK(saved == 0 && has(said, "OK: ") == 8 && has(said, "OPTIONAL") == 0);
  for (const char* wrong : {"", "check", "boat", "tower now", "radio check anyway"}) CHECK(role(wrong).size() == 1 && saved == -1);
  // The app cuts nothing off: a line fits in what it is sent in.
  for (const bool tower : {true, false}) for (const Part& x : parts_for(tower, PartsSeen{})) CHECK(x.name.size() + x.about.size() < 240);
}

static void a_tower_and_its_app() {
  Town t({"Ana"});
  std::vector<Bytes> got;
  std::vector<std::string> said;
  TowerPanel p(t.people["Ana"].flash, *t.w.tower, esp32s3_board, [&](const std::string& s) { said.push_back(s); });
  p.start();
  p.command("device led 21");
  CHECK(p.devices.get("led") && said.back() == "Saved." && p.pin_code >= 100000);
  p.to_app = [&](const Bytes& b) { got.push_back(b); };
  p.app_connected(true);
  p.from_app({22, 9});
  p.from_app({1, 0, 0, 0, 0, 0, 0, 0});
  CHECK(got.size() == 2 && got[0][0] == 13 && got[1][0] == 5 && tail(got[1], 58) == "Hill");
  p.on_print("quiet");
  CHECK(got.size() == 2);
  p.from_app({0xC0});
  p.on_print("joined: Ana");
  CHECK(got.size() == 4 && got[2][0] == 0xD0 && (got[2][2] & 0x80) && got[3][0] == 0xD1);
  // LoRa counts as connected only while its radio answers.
  bool works = false;
  for (const bool now : {false, true, false}) {
    if (!p.lora_works) { CHECK(!(got[2][2] & 16)); p.lora_works = [&] { return works; }; }
    works = now;
    got.clear();
    p.from_app({0xC0});
    CHECK(!got.empty() && got[0][0] == 0xD0 && bool(got[0][2] & 16) == now);
  }
  // Long lines, both ways.
  got.clear();
  p.from_app({0xCB, 'd', 'e', 'v', 'i'});
  p.from_app({0xC1, 'c', 'e', ' ', 'l', 'e', 'd', ' ', '4', '7'});
  CHECK(p.devices.get("led")->pins[0] == 47);
  got.clear();
  const std::string longest(400, 'x');
  p.on_print(longest);
  std::string joined;
  for (const auto& b : got) { CHECK(b.size() <= Handset::max_frame); joined += tail(b, 1); }
  CHECK(joined == longest && got.size() == 3 && got[0][0] == 0xDC && got[1][0] == 0xDC && got[2][0] == 0xD1);
  // Placement test.
  int looked = 0;
  p.on_listen = [&] { looked++; };
  p.tick(100);
  p.from_app({0xC4});
  p.from_app({0xC4});
  CHECK(looked == 1 && got.back() == (Bytes{0xDF, 0xC4, 1}));
  const SigningKey far = SigningKey::generate();
  Mesh other(t.people["Ana"].flash, far, [](const Bytes&) {}, [] { return today; });
  const Bytes direct = other.advert("Hilltop", true);
  CHECK(Mesh::sender_of(direct) && Mesh::sender_of(direct)->name == "Hilltop" && Mesh::sender_of(direct)->id == far.pub[0] && !Mesh::sender_of(direct)->tower);
  Bytes repeated = direct;
  repeated[1] = 2;
  repeated.insert(repeated.begin() + 2, {0x11, 0x22});
  CHECK(Mesh::sender_of(repeated) && Mesh::sender_of(repeated)->id == 0x22 && Mesh::sender_of(repeated)->name.empty() && Mesh::sender_of(repeated)->tower);
  const Bytes near = Mesh::who_is_near(0x04030201);
  CHECK(near == hex("2e00800401020304"));
  CHECK(!Mesh::sender_of(near) && Mesh::sender_of(hex("2e009214010203047700000000000000"))->id == 0x77 && Mesh::sender_of(hex("2e009214010203047700000000000000"))->tower);
  got.clear();
  p.saw_lora(direct, -80, 30, 100);
  p.saw_lora(repeated, -120, -24, 100);
  p.saw(Method::halow, "aabbccddeeff", "", -90, 127, 100);
  p.from_app({0xC4});
  CHECK(got.size() == 4);
  int strong = 0, bad = 0, weak = 0;
  for (const auto& b : got) {
    if (b[0] != 0xDA) continue;
    strong += b[1] == 2 && b[2] == 3 && int8_t(b[3]) == -80;
    bad += b[1] == 2 && b[2] == 0;
    weak += b[1] == 1 && b[2] == 1;
  }
  CHECK(strong == 1 && bad == 1 && weak == 1);
  p.tick(800);
  got.clear();
  p.from_app({0xC4});
  CHECK(got.size() == 1 && looked == 2);
  for (int i = 0; i < 5000; i++) {
    uint8_t n;
    random_bytes(&n, 1);
    Bytes r(n % 100);
    random_bytes(r.data(), r.size());
    if (!r.empty() && r[0] != 0xC1 && r[0] != 0xCB) p.from_app(r);
  }
}

// With a word: only the tests that have it in their name.
int main(int argc, char** argv) {
  if (!crypto_init()) return 1;
  struct { const char* name; void (*run)(); } tests[] = {
      {"AES known values", aes_known_values}, {"pins", pins}, {"GPS and battery", gps_and_battery}, {"LoRa modem", lora_modem}, {"updating the LoRa board", lora_board_update}, {"MeshCore texts", meshcore_texts},
      {"the app talks", the_app_talks}, {"the app sends voice", the_app_sends_voice}, {"the app sends files", the_app_sends_files}, {"voice waits for the phone", voice_waits_for_the_phone}, {"help over LoRa", help_over_lora}, {"help reaches every admin", help_reaches_every_admin}, {"the old list of admins", the_old_list_of_admins}, {"a guessed code", a_guessed_code}, {"place in adverts", place_in_adverts}, {"packets for a hub, and names", packets_and_names}, {"group names", group_names}, {"signal bars and registration", bars_and_registration}, {"ready-made messages", ready_messages},
      {"falls back to LoRa", falls_back_to_lora}, {"parts for a job", parts_for_a_job}, {"a tower and its app", a_tower_and_its_app}};
  for (auto& t : tests) {
    if (argc > 1 && !std::strstr(t.name, argv[1])) continue;
    const int before = failures;
    t.run();
    std::printf("%s  %s\n", failures == before ? "ok  " : "FAIL", t.name);
  }
  std::printf("%d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
