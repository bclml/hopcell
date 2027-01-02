// A tower and a radio, without the hardware: they take packets and typed commands in, and give
// packets and text out. The firmware connects them to HaLow, flash and USB. Tests connect them to
// each other.
#pragma once
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include "hopcell/canada.h"
#include "hopcell/join.h"
#include "hopcell/message.h"
#include "hopcell/signal_map.h"
#include "hopcell/speed.h"
#include "hopcell/update.h"

namespace hopcell {

// Must survive a power cut. put() returns false if the value was not saved.
struct Storage {
  virtual ~Storage() = default;
  virtual std::optional<Bytes> get(const char* name) = 0;
  virtual bool put(const char* name, const Bytes& value) = 0;
};

using Peer = std::string;  // whatever the network uses as an address
using Send = std::function<void(const Peer& to, const Bytes& packet)>;
using Print = std::function<void(const std::string& line)>;

enum class Packet : uint8_t { hello = 1, reply = 2, proof = 3, answer = 4, data = 5, meet = 6 };  // meet: between towers of networks that haven't joined

// What travels inside an encrypted data packet. Empty means "are you there?".
enum class Inside : uint8_t {
  message = 1,   // radio to tower: carry this
  answer = 2,    // tower to radio: what became of it
  deliver = 3,   // tower to radio or tower: here is a message
  received = 4,  // and the reply to that: stop sending it
  people = 5,    // radio to tower: who is here?
  person = 6,
  who = 7,       // send me this person's key
  groups = 8,    // radio to tower: the groups it belongs to
  notice = 9,    // a signed ban, removal and so on
  routes = 10,   // tower to tower: who can be reached through me
  power = 11,    // tower to radio: the battery is low
  mesh = 12,     // a whole MeshCore packet, unchanged
  offer = 13,    // both ways: firmware updates, see update.h
  ask = 14,
  data = 15,
  time = 16,     // to a tower: what time it is. It listens only if it has lost its own
  box = 17,      // between a box and the people who may use it, passed on by towers. See box.h
  board = 18,    // the tower's bulletin board
  speed = 19,    // a test of this link, see speed.h
  pact = 21,     // joined networks and votes, see pact.h
  map = 22,      // the signal map, see signal_map.h and MapStep
  home = 23,     // a packet from or for somebody who shares a home radio, see home.h
  neighbour = 24,  // between the boxes of two neighbours, see neighbour.h
};
// The second byte of an Inside::neighbour. hello: 1 if a box is there, 0 if it left. sorry: from a tower that doesn't
// pass it on, a Neighbours::State. call and rest: a packet that the boxes locked, where a call goes first.
enum class NeighbourStep : uint8_t { hello = 1, call = 2, rest = 3, sorry = 4 };
// The first byte of an Inside::map. A radio only sends give and ask. Towers use all but taken.
enum class MapStep : uint8_t {
  give = 1,      // number (0: no answer wanted), squares
  ask = 2,       // part, check: send me this part, unless your check is the same
  here = 3,      // part, squares: some of what was asked for
  end = 4,       // part, how many squares came (0xFFFF: the check is the same), MapAnswer
  taken = 5,     // number, MapAnswer: the answer to give
};
enum class MapAnswer : uint8_t { ok = 0, off = 1, wait = 2, bad = 3 };  // off: its owner doesn't want the map on it
enum class Answer : uint8_t { sent = 0, holding = 1, slow_down = 2, unknown_person = 3, no_permission = 4, low_power = 5, line_busy = 6, too_old = 7 };

// Numbers every packet, so a packet sent twice or replayed is dropped.
class Link {
 public:
  explicit Link(const Session& s) : session_(s) {}
  const Session& session() const { return session_; }
  Bytes pack(const Bytes& plain);  // empty when the numbers have run out: join again
  std::optional<Bytes> unpack(const Bytes& packet);

 private:
  Session session_;
  uint32_t sent_ = 0, received_ = 0;
};

class Node {
 public:
  Node(Storage& s, const HardwareId& hw, const canada::CertifiedRadio& r, Send send, Print print);
  virtual ~Node() = default;
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;

  virtual bool start();  // false if saved data can't be read or written; the radio must stay off
  void command(const std::string& line);
  virtual void receive(const Peer& from, const Bytes& packet) = 0;
  virtual void tick(uint32_t seconds) = 0;  // call about once a second with seconds since start
  void poll(uint32_t milliseconds) { speed_.poll(milliseconds); }  // often

  // For box.h. The network carries these without being able to read them.
  std::function<void(const Id& from, const Bytes& body)> on_box;
  virtual bool send_box(const Id& to, const Bytes& body) = 0;  // false if there is nobody to pass it on
  static constexpr size_t max_box = 1250;
  static constexpr uint8_t box_relays = 5;
  // The neighbour link, see neighbour.h. With what goes around it, one still fits in a HaLow packet.
  static constexpr size_t max_neighbour = 1336;
  static constexpr uint8_t neighbour_relays = 3;  // towers after the first one. Each takes the same time on the air again

  // True only after a person has confirmed the certification number on the radio's label.
  bool may_transmit() const { return label_ok_; }
  // For a phone on a home radio (home.h): it has no HaLow radio of its own, so there is no label to read.
  // The home radio's own label was confirmed, or it would not be on a tower.
  void has_no_radio() { no_radio_ = label_ok_ = true; }
  Time now() const { return clock_ ? clock_ + (seconds_ - clock_at_) : 0; }
  const PublicKey& key() const { return key_.pub; }
  const SigningKey& signing_key() const { return key_; }

  // Turns on updates. `version` is that of the running program.
  void use_updates(Programs& programs, uint32_t version);
  Updater& updater() { return updater_; }
  const std::optional<PublicKey>& owner() const { return owner_; }
  void log_event(const std::string& event) { remember(event); }  // from the firmware
  // Commands that belong to the firmware itself. Returns false if it isn't one.
  std::function<bool(const std::string& word, const std::string& rest)> firmware_command;
  // From GPS, a person, or a clock that kept running through a restart.
  void set_time(Time t) { guess_time(t); sure_ = true; if (on_time) on_time(t); time_was_set(); }
  // Close, but it may be behind. Something better replaces it.
  void guess_time(Time t) { clock_ = t; clock_at_ = seconds_; }
  bool time_is_sure() const { return sure_; }
  std::function<void(Time)> on_time;  // so the firmware can keep it through a restart
  // An update is waiting, and restarting now disturbs nobody.
  bool should_restart() const { return updater_.ready() && idle(); }

  // The networks that joined this one.
  const Pact& pact() const { return pact_; }
  void set_pact_room(size_t bytes) { pact_room_ = bytes; }  // before it starts. See Pact::set_room
  std::function<void(const std::string& text)> on_news;  // something the owner should hear about
  std::string describe(const Proposal& p) const;         // in a few words
  std::string network_name(const Id& network) const;

 protected:
  // Passing papers on. Each side tells which it has, and the other sends what is missing.
  static constexpr uint32_t papers_every = 60, papers_again = 5;
  static constexpr size_t papers_at_once = 12;
  enum class PactStep : uint8_t { paper = 1, list = 2, near = 3, waiting = 4, allow = 5, decline = 6, near_size = 7, spot = 8, part = 9 };
  bool start_pact();
  std::vector<Bytes> paper_lists(const Id& network) const;
  std::vector<Bytes> missing(Reader& r, const Id& network);
  bool take_paper(const Bytes& paper);    // and tells the owner
  // One message, or several for a paper that doesn't fit: its name, which part, how many parts, up to `part_size` bytes.
  // The parts go in a random order, and no more than `parts_at_once`, because what doesn't fit in the other side's
  // queue is lost. Whoever still misses some says so with the next list, and keeps what it has.
  static constexpr size_t part_size = 1200, parts_at_once = 16, max_unfinished = 4, papers_a_second = 40;
  static std::vector<Bytes> paper_packets(const Bytes& paper);
  std::optional<Bytes> take_part(Reader& r, const Id& from);  // the paper, once all of it is here
  struct Unfinished { Id from; Pact::Name name; std::vector<Bytes> parts; uint32_t seen = 0; };
  std::vector<Unfinished> unfinished_;
  void drop_unfinished();
  uint32_t given_at_ = 0;                 // what `missing` gave this second
  size_t given_ = 0;
  uint32_t pact_saves_every() const { return pact_.used() > 16 * 1024 ? 60 : 5; }  // a big one takes a while, and wears the memory
  virtual void spare_room() {}            // gives up something saved that matters less
  size_t pact_room_ = 400 * 1024;
  void save_pact();
  Pact pact_;
  uint32_t papers_at_ = 0, pact_saved_ = 0;

  // Kept for bug reports. Never message text, names or keys.
  void remember(const std::string& event);
  virtual void send_update(const Peer& to, const Bytes& inside) = 0;
  virtual bool idle() const = 0;
  Updater updater_;
  SpeedTest speed_;
  std::string speed_said_;  // the last result
  virtual bool run(const std::string& word, const std::string& rest) = 0;
  virtual void status() = 0;
  virtual Time earliest_time() const { return 0; }
  virtual void time_was_set() {}
  bool save(const char* name, const Bytes& value);
  bool started_ = false;
  Storage& storage_;
  HardwareId hardware_;
  Send send_;
  Print print_;
  SigningKey key_;
  std::optional<PublicKey> owner_;
  uint32_t seconds_ = 0;

 private:
  const canada::CertifiedRadio& radio_;
  bool label_ok_ = false, no_radio_ = false;
  std::deque<std::string> events_;
  Time clock_ = 0;
  uint32_t clock_at_ = 0;
  bool sure_ = false;
};

class TowerNode : public Node {
 public:
  static constexpr size_t max_joining = 8;
  static constexpr size_t max_connected = 32;
  static constexpr size_t max_notices = 256;
  static constexpr uint32_t join_timeout = 10;
  static constexpr uint32_t silent_timeout = 45;

  static constexpr size_t max_people = 128;
  static constexpr size_t max_groups = 16;           // for each person
  static constexpr size_t max_waiting = 1200;        // messages and pieces of recordings
  static constexpr size_t max_voice_each = 3 * VoicePiece::max_pieces;  // held for one person
  static constexpr uint32_t public_for = 30;         // seconds a Public message is retried
  static constexpr int texts_per_minute = 10;
  static constexpr int pieces_per_minute = 2 * VoicePiece::max_pieces;
  static constexpr int file_pieces_per_minute = 2 * FilePiece::max_pieces;
  static constexpr size_t max_files_each = 2 * FilePiece::max_pieces;  // held for one person
  static constexpr size_t max_file_waiting = max_waiting / 2;          // files never fill the tower
  static constexpr int receipts_per_minute = 60;
  static constexpr int live_per_minute = 900;
  static constexpr int boxes_per_minute = 120;
  static constexpr int hellos_per_minute = 60;       // on the neighbour link
  static constexpr size_t max_call_each = 24000;     // bytes a second on the air for one person's side of a neighbour's call
  static constexpr int emergency_recordings = 3;     // for each person, until an admin answers
  static constexpr uint32_t live_limit = 60;         // seconds one admin may talk
  static constexpr uint32_t routes_every = 10;
  static constexpr uint32_t save_every = 300;
  static constexpr uint32_t save_clock_every = 3600;
  static constexpr uint32_t member_may_move = 30 * 86400;  // seconds an ordinary member may move a lost clock

  using Node::Node;
  bool start() override;
  void receive(const Peer& from, const Bytes& packet) override;
  void tick(uint32_t seconds) override;
  size_t connected() const { return links_.size(); }
  size_t waiting() const { return waiting_.size(); }
  std::string name() const { return tower_ ? tower_->credential.pass.name : "New tower"; }
  std::function<void(const Bytes&)> on_app_update;  // as in RadioNode

  // Meeting the tower of another network. The firmware joins it as a guest, calls visit() with the
  // address for a first call, and leaves when visiting() is false.
  struct Size { uint8_t networks = 0, towers = 0, people = 0; };  // 0: it didn't say. 255: that many or more
  struct Near { PublicKey owner{}; Id tower{}; std::string name; Time seen = 0; Pact::Name given{}; Size size; };
  static constexpr size_t max_near = 16;
  // A tower of another network that this one hears, and where it is. 0, 0: its owner didn't say.
  struct Spot { PublicKey key{}; Id network{}; std::string name; int32_t lat = 0, lon = 0; Time at = 0; };
  static constexpr size_t max_spots = 24;
  static constexpr Time spot_lasts = 7 * 86400;
  // What this tower tells everyone in HaLow reach. The firmware gives it with the answer to each
  // scan, and hands over what a scan finds. Empty: nothing to tell.
  const Bytes& shout() const { return shout_; }
  void heard(const Bytes& advert);
  const std::vector<Spot>& spots() const { return spots_; }
  bool put_at(int32_t lat, int32_t lon);       // 0, 0: nowhere
  static constexpr uint32_t visit_lasts = 20;
  bool may_visit() const;                      // false in an emergency, on a low battery, or before setup
  void visit(const Peer& everyone);
  bool visiting() const { return visiting_ && seconds_ - visit_since_ <= visit_lasts; }
  std::optional<Id> visited() const { return visited_; }  // the network it belongs to
  const std::vector<Near>& near() const { return near_; }
  // There is something to hand to that network, such as a request, or an answer is awaited.
  int wants_to_meet(const Id& network) const;   // 0: no, 1: an answer is awaited, 2: now
  bool should_link(const Id& network) const { return tower_ && network != network_id(*owner_) && pact_.may_link(network); }
  // The channel that was voted, once its hour has passed. 0: none, or this tower keeps its own.
  int voted_channel() const;
  bool follows() const { return follows_; }
  void follow(bool yes);
  void alone(bool yes);

  // How much memory held messages may use. The firmware sets it from what the board has.
  void set_memory(size_t bytes) { memory_ = bytes; }
  // Joins another tower as well. `everyone` is the address for the first call to it.
  void link_to(const Peer& everyone) { uplink_ = everyone; }
  // Battery charge, 0 to 100. Leave unset on mains power.
  void set_battery(int percent);
  bool wants_radio() const;     // false below 25%, except in an emergency
  bool should_shut_down() const { return battery_ <= 10; }
  void save_held();             // also done every few minutes
  int battery() const { return battery_; }
  bool send_box(const Id& to, const Bytes& body) override;

  // The bulletin board: short notes for everyone on this tower.
  static constexpr size_t max_notes = 40, max_notes_each = 5, max_note = 120;
  static constexpr uint32_t max_note_days = 30;
  bool remove_note(const std::string& id);  // for the tower's owner

  // The signal map that everyone on the network adds to. Its owner can switch it off.
  const SignalMap& signal_map() const { return map_; }
  bool keeps_map() const { return map_on_; }
  std::vector<std::string> settings() const;  // for a backup: the commands that set them again
  void limit_map(size_t squares) { map_.limit(squares); }  // before start()
  static constexpr uint32_t map_every = 40;       // seconds between comparing a part with the towers beside it
  static constexpr uint32_t save_map_every = 1800;
  static constexpr int maps_per_minute = 240;     // for each radio. A first map comes in many small packets
  bool emergency_open() const { return emergency_until_ > now(); }

  // The neighbour link. Off until this tower's owner turns it on.
  bool carries_neighbours() const { return neighbours_; }
  void set_width(int mhz);  // of the HaLow channel, for how much fits

  // MeshCore over LoRa. Packets pass through unchanged.
  std::function<void(const Bytes&)> on_mesh_out;
  void mesh_in(const Bytes& packet);

  // People who share one home radio (home.h) each have their own connection here, with their own key. Their
  // packets come inside the home radio's connection, so a ban on the home radio stops them too.
  // Such a person's address is made of the radio's address and a number.
  static constexpr uint8_t max_at_home = 8;    // for each home radio
  static Peer home_peer(const Peer& radio, uint8_t number) { return "home:" + std::string(1, char(number)) + radio; }
  static bool at_home(const Peer& p) { return p.size() > 6 && p.compare(0, 5, "home:") == 0; }  // a radio's own address is 6 bytes, or 7 with a U in front

 protected:
  void send_update(const Peer& to, const Bytes& plain) override;
  bool idle() const override { return !emergency_open() && seconds_ > 60; }
  bool run(const std::string& word, const std::string& rest) override;
  void status() override;
  Time earliest_time() const override { return newest_notice_; }
  void time_was_set() override;

 private:
  struct Joining { std::unique_ptr<TowerJoin> join; uint32_t since; };
  struct Connected { Link link; uint32_t heard; bool ours = false; uint32_t checked = 0; };
  struct Person {
    Credential credential;
    std::vector<Id> groups;
    Id via{};                     // the neighbour tower that reaches them, if they aren't here
    uint8_t hops = 0;             // 0: not reachable through another tower
    uint32_t route_seen = 0;
    uint32_t seen = 0, minute = 0, checked = 0;
    int texts = 0, pieces = 0, files = 0, receipts = 0, live = 0, emergencies = 0, boxes = 0, papers = 0, maps = 0, hellos = 0;
    Id tag{};                     // their hardware ID here, once they have been on this tower
    void new_minute(uint32_t s) { if (s - minute >= 60) { minute = s; texts = pieces = files = receipts = live = boxes = papers = maps = hellos = 0; } }
  };
  struct Waiting {
    MessageId id;
    Id from, to;                  // `to` is a person, or a neighbour tower when for_tower is set
    std::shared_ptr<const Bytes> packet;
    Kind kind;
    bool for_tower, keep;
    uint32_t until, next;
    uint8_t tries = 0;
  };
  using Links = std::map<Peer, Connected>;
  using Key = std::pair<Id, MessageId>;

  bool load_network();
  bool load_notices();
  bool save_notices();
  bool load_held();
  bool own_key_works();
  void drop_disallowed();
  void drop_expired();
  bool allowed(const Credential& c) const;
  void forget(const Id& who);
  bool take_notice(const Notice& n, Result& result);
  void warn(const Notice& n, const Bytes& raw);
  bool ours(const Pass& p) const { return p.network == network_id(*owner_); }
  void on_meet(const Peer& from, const Bytes& body);
  Bytes meet_packet(bool answer, const PublicKey* to) const;
  Pact::Name given_to(const PublicKey& other) const;
  void save_near();
  void load_near();
  void send_near(Links::iterator to);
  Near& met(const PublicKey& owner, const Pass& tower);
  void announce();                             // over HaLow at any time, over LoRa once a day at most
  Bytes make_shout() const;
  void send_own_card(Links::iterator to);
  void save_spots();
  void send_requests(Links::iterator to);
  void spread_paper(const Bytes& paper, const Peer& except);
  void on_pact(const Peer& from, Reader& r);
  void pact_tick();
  void start_clock_at(Time t);
  void save_clock();
  void told_time(Time t, const Pass& by);
  void tell_time(Links::iterator to);

  static bool is_tower(const Links::value_type& l) { return l.second.link.session().peer.pass.role == Role::tower; }
  static const Pass& pass_of(const Links::value_type& l) { return l.second.link.session().peer.pass; }
  Links::iterator link_of(const Id& who);
  Links::iterator next_hop(const Person& p, const Id& id);
  bool lives_here(const Id& id) { return link_of(id) != links_.end() || people_.at(id).hops == 0; }
  void send_inside(Links::iterator to, const Bytes& plain);
  void on_home(const Peer& radio, Reader& r);
  void connect(const Peer& from, const Session& s, bool ours);
  void remember(const Credential& c);
  void send_person(Links::iterator to, const Id& person);
  void send_routes();
  void on_inside(const Peer& from, const Bytes& plain);
  void on_routes(const Id& neighbour, Reader& r);
  std::optional<Answer> take(const Credential& from, const Bytes& raw, Envelope& e);
  Answer permission(Person& who, const Envelope& e);
  bool relay(const Id& neighbour, Envelope e);
  Answer spread(Envelope e, const Id* came_from);
  bool take_emergency(const Envelope& e);
  bool make_room(size_t bytes, const Id& sender);
  bool room_for_file(size_t copies, size_t bytes) const;
  void hold(const Envelope& e, const Id& to, bool for_tower, const std::shared_ptr<const Bytes>& packet, uint32_t until, bool keep);
  void deliver();
  void note(const std::string& line);
  void pass_box(const Id* came_from, uint8_t relays, const Arr<8>& tag, const Id& to, const Id& from, const Bytes& body);
  void on_board(Links::iterator from, Reader& r);
  void load_board();
  void save_board();
  void on_map(Links::iterator from, Reader& r);
  void map_tick();
  void load_map();
  void save_map();
  void switch_map(bool on);
  void forget_saved_map();
  void spare_room() override { forget_saved_map(); }
  uint16_t today() const { return uint16_t(now() / 86400); }
  void hold_mesh(const Bytes& packet);
  void send_held_mesh(Links::iterator to);

  void on_neighbours(const Peer& from, Reader& r);
  void neighbour_tick();
  bool room_for_neighbour(const Id& sender, bool call, size_t bytes);
  void switch_neighbours(bool on);
  struct Spent { size_t calls = 0, rest = 0; };  // bytes on the air in this second
  std::map<Id, Spent> spent_;
  size_t spent_calls_ = 0, spent_rest_ = 0, sharing_ = 0, neighbour_room_ = 37500;
  bool neighbours_ = false, messages_wait_ = false;

  struct Note { Arr<4> id{}; Id by{}; std::string name; Time at = 0, until = 0; std::string text; };
  std::vector<Note> board_;
  SignalMap map_;
  bool map_on_ = true;
  std::deque<Arr<8>> recent_boxes_;
  // MeshCore texts for people who are away. They stay locked: only a MeshCore radio can read them.
  struct MeshHeld { Id to; Bytes packet; uint32_t until; };
  static constexpr size_t max_mesh_held = 100, max_mesh_each = 20;
  std::deque<MeshHeld> mesh_held_;

  std::map<Id, Person> people_;
  std::deque<Waiting> waiting_;
  size_t memory_ = 4 * 1024 * 1024, used_ = 0;
  bool held_changed_ = false, held_loaded_ = false;
  std::deque<Key> recent_, recent_live_;
  std::deque<Arr<32>> recent_notices_;
  std::deque<std::string> log_;
  std::unique_ptr<Tower> tower_;
  std::map<Peer, Joining> joining_;
  Links links_;
  Time newest_notice_ = 0;
  Time guess_ = 0, saved_clock_ = 0;  // where the clock started after a restart
  uint32_t guess_at_ = 0, save_clock_at_ = 0;

  Time emergency_until_ = 0, emergency_said_ = 0;
  Bytes emergency_news_;
  Id speaker_{};
  uint32_t speaking_since_ = 0, spoke_ = 0, rest_until_ = 0;
  Id rested_{};

  int battery_ = 100;
  bool radio_resting_ = false;
  size_t next_notice_ = 0;

  std::vector<Near> near_;
  std::vector<Spot> spots_;
  Bytes shout_, mesh_shout_;
  int32_t lat_ = 0, lon_ = 0;
  uint32_t shout_at_ = 0, air_next_ = 0;
  Time aired_ = 0;                            // when it last went over LoRa
  std::deque<Pact::Name> warned_;             // so a restart doesn't warn about the same bans again
  bool visiting_ = false, follows_ = true, out_ = false;
  uint32_t visit_since_ = 0, meet_minute_ = 0, pact_changes_ = 0;
  int meets_ = 0;
  Peer visit_to_;
  std::optional<Id> visited_;

  Peer uplink_, up_from_;
  Radio as_radio_;
  std::unique_ptr<RadioJoin> up_;
  uint32_t up_next_ = 0;
};

// Something for the person holding the radio, or for the app.
struct Incoming {
  Kind kind = Kind::text;       // text, voice, live, emergency, group_key or file
  MessageId id{};
  Pass from;
  std::string where;            // a group's name, "Public", or empty for a private message
  Id to{};
  bool emergency = false;
  uint8_t hops = 0;             // towers it came through
  Time sent = 0;
  std::string text;             // or the file's name
  Codec codec = Codec::opus;
  uint8_t seconds = 0;
  uint16_t number = 0;          // live voice only
  Bytes sound;                  // or what is in the file
  EmergencyNews news;
};
// Whether the radio is on the network, and if not, what is missing. The app explains each one.
enum class Registration : uint8_t {
  connected = 0, label = 1, no_network = 2, no_name = 3, no_time = 4, no_tower = 5, waiting_for_admin = 6,
  banned = 7, asking_again = 8, refused = 9, too_many_requests = 10
};
struct BoardNote { Arr<4> id{}; Time at = 0, until = 0; bool mine = false; std::string name, text; };
enum class BoardAnswer : uint8_t { ok = 0, too_many = 1, full = 2, not_yours = 3, bad = 4 };
enum class Progress : uint8_t { sent = 0, held = 1, delivered = 2, played = 3, failed = 4 };

class RadioNode : public Node {
 public:
  static constexpr uint32_t retry_every = 5;
  static constexpr uint32_t ask_again_every = 60;
  static constexpr uint32_t check_every = 10;
  static constexpr uint32_t silent_timeout = 35;
  static constexpr size_t max_outgoing = 40;
  static constexpr size_t max_recordings = 6;
  static constexpr size_t max_files = 2;            // waiting to go
  static constexpr uint32_t file_no_answer = 60;    // an older tower doesn't know about files
  static constexpr uint32_t file_stuck = 600;
  static constexpr uint32_t people_every = 600;
  static constexpr size_t max_people = 128;
  static constexpr size_t max_groups = 16;
  static constexpr size_t max_carried_notices = 16;

  RadioNode(Storage& s, const HardwareId& hw, const canada::CertifiedRadio& r, Peer everyone, Send send, Print print);
  bool start() override;
  void receive(const Peer& from, const Bytes& packet) override;
  void tick(uint32_t seconds) override;
  bool connected() const { return link_ != nullptr; }
  Registration registration() const;
  bool has_key() const { return radio_.credential.has_value(); }
  void ask_now() { if (!link_) stop(0); }  // for a key, or to join, without waiting for the next try
  void look_again() { stop(0); }           // the way to the tower changed: join again
  bool emergency_open() const { return emergency_until_ > now(); }
  std::string tower_name() const { return link_ ? link_->session().peer.pass.name : ""; }
  PublicKey tower_key() const { return link_ ? link_->session().peer.pass.key : PublicKey{}; }  // zeros: no tower
  Level level() const { return radio_.credential ? radio_.credential->pass.level : Level::none; }
  const std::string& name() const { return radio_.name; }

  const std::map<Id, Credential>& people() const { return people_; }
  void look_for_people() { if (link_) ask_people(); }  // it does so only now and then
  bool here(const Id& person) const { return link_ && here_.count(person); }
  const std::vector<Group>& groups() const { return groups_; }
  bool add_group(const Group& g);
  bool leave_group(const Id& id);
  bool invite(const Id& person, const Group& g);

  // `to` is a person, a group or to_everyone. Returns the message's ID, or nothing if it can't go.
  std::optional<MessageId> send_text(const Id& to, const std::string& text, bool emergency = false);
  std::optional<MessageId> send_voice(const Id& to, Codec codec, uint8_t seconds, const Bytes& sound, Range range = Range::local, bool emergency = false);
  bool send_live(const Id& to, const MessageId& talk, uint16_t number, Codec codec, const Bytes& sound);
  // To a person or a group, only while on a tower. It keeps going if the tower is lost for a while.
  std::optional<MessageId> send_file(const Id& to, const std::string& name, const Bytes& content);
  void received(const Id& from, const MessageId& id);    // a file or recording is safe on the phone, or was played
  void hold_voice(bool yes) { hold_voice_ = yes; }       // then received() tells the sender, not this class
  void allow_files(bool yes) { files_ok_ = yes; }        // a board needs extra memory for them
  void played(const Id& from, const MessageId& recording);
  // Text to every admin, and to Public. Returns how many admins it is going to.
  size_t call_for_help(const std::string& place);
  static constexpr const char* no_place = "No location available";
  static std::string help_text(const std::string& name, const std::string& place);
  bool send_news(EmergencyStep step, const Id& person = {});

  std::function<void(const Incoming&)> on_incoming;
  std::function<void(const MessageId&, Progress)> on_progress;
  std::function<void(const Id&)> on_person;
  std::function<void(const Credential&)> on_key;        // every good key a tower tells about, also when people_ is full
  std::function<void(const Bytes&)> on_mesh;
  std::function<void(const Bytes&)> on_app_update;  // update steps for the app, whose address is "app"
  bool send_mesh(const Bytes& packet);  // false if there is no tower to pass it to
  // For the people who share this radio at home (home.h): one of their packets to the tower, and one back.
  static constexpr size_t max_home = 1370;  // with what goes around it, it still fits in one HaLow packet
  bool send_home(uint8_t number, const Bytes& packet);
  std::function<void(uint8_t number, const Bytes&)> on_home;
  bool send_box(const Id& to, const Bytes& body) override;
  // The neighbour link, for a box at this radio's home. HaLow only. False if there is no tower.
  bool send_neighbour(NeighbourStep step, const Id& to, const Bytes& body);
  std::function<void(NeighbourStep step, const Id& from, const Bytes& body)> on_neighbour;
  std::optional<Id> person(const std::string& who);  // by name or code. Says why if there isn't exactly one
  // The tower's bulletin board. False if there is no tower. An older tower never answers.
  bool read_board();
  bool post_note(const std::string& text, uint8_t days);
  bool remove_note(const Arr<4>& id);
  // The signal map, for the app: a MapStep that is give or ask, and what follows it. False if there is no
  // tower. The answers come to on_map in the same form. The radio itself keeps nothing of it.
  bool send_map(const Bytes& step);
  std::function<void(const Bytes&)> on_map;
  // The networks near its tower that haven't joined, for the owner.
  struct NearNetwork { PublicKey owner{}; std::string tower; Time seen = 0; TowerNode::Size size; };
  bool is_owner() const { return issuer_.has_value(); }  // it holds the key of its network
  const std::vector<NearNetwork>& near() const { return near_; }
  const std::vector<TowerNode::Spot>& spots() const { return spots_; }
  std::function<void(const BoardNote&)> on_note;
  std::function<void(BoardAnswer)> on_board;  // after the last note

 protected:
  void send_update(const Peer& to, const Bytes& plain) override;
  bool idle() const override { return outgoing_.empty() && recordings_.empty() && arriving_.empty() && !next_alarm_ && seconds_ > 60; }
  bool run(const std::string& word, const std::string& rest) override;
  void status() override;

 private:
  struct Outgoing { Envelope message; uint32_t next = 0; MessageId part_of{}; };  // part_of: the recording or file, if any
  struct Recording { MessageId id; Id to; Codec codec; uint8_t seconds; Bytes sound; Range range; bool emergency; size_t next = 0; Kind kind = Kind::voice; uint32_t answered = 0, moved = 0; };
  struct Unconfirmed { MessageId id, envelope; Id to; std::string name; Time until; };
  struct Arriving { std::vector<Bytes> pieces; size_t have = 0; uint32_t last = 0; Kind kind = Kind::voice; };
  using Key = std::pair<Id, MessageId>;

  void begin();
  void stop(uint32_t wait);
  void send_inside(const Bytes& plain);
  void on_inside(const Bytes& plain);
  bool on_message(const Envelope& e);
  void on_neighbours(Reader& r);
  bool trusted(const Credential& c) const { return pact_.check(c, now()) == Result::ok; }
  void set_owner(const PublicKey& o);
  bool load_owner_key();
  bool renew_own_key();
  void pact_tick();
  void on_pact(Reader& r);
  void paper_news(const Bytes& paper);
  void watch_votes();
  void say_news(const std::string& text);
  void network_command(std::string rest);
  void net_command(std::string rest);
  void show_networks();
  bool issue_paper(const Bytes& paper);       // made here
  bool start_vote(const Proposal& p);          // with this radio's yes
  Proposal merge_with(const PublicKey& other) const;
  std::string home_name(const Short& home) const;
  void do_merges();                            // what the owner's radio does by itself after such a vote
  void list_admins(const PublicKey* gone = nullptr);
  const SigningKey* voter() const;             // null if this radio has no vote
  void give_notice(Action a, std::string rest);
  std::optional<Issuer> signer() const;
  std::optional<Credential> person_or_tower(const std::string& who) const;
  void show(const Incoming& i);
  void on_answer(const MessageId& id, Answer a);
  void tell(const MessageId& id, Progress p);
  void send_waiting();
  void ask_people();
  void send_groups();
  std::optional<Envelope> make(Kind kind, const Id& to, const Bytes& plain, Range range, bool emergency);
  bool queue(const Envelope& e);
  void line_up(const Envelope& e, const MessageId& part_of);
  void drop(const MessageId& recording);
  std::optional<Bytes> piece(const Id& from, const MessageId& of, size_t index, size_t count, const Bytes& data, Kind kind);
  const Group* group(const Id& id) const;
  std::string name_for(const Id& to) const;
  // By name or code. Says why if there isn't exactly one.
  std::optional<Id> find(const std::string& who, bool groups_too);
  bool save_groups();

  std::optional<Issuer> issuer_;
  HardwareSecret net_secret_{};
  std::string net_name_;
  uint32_t merged_at_ = 0;
  uint32_t pact_changes_ = 0;
  std::vector<NearNetwork> near_;
  std::vector<TowerNode::Spot> spots_;
  struct Asking { AccessRequest request; uint32_t seen; };
  std::vector<Asking> asking_;               // for access, on the tower this radio is on
  void answer_request(bool yes, std::string rest);
  std::map<Id, Credential> people_;
  std::map<Id, bool> here_;
  bool list_full_ = false;                   // the owner was told that no more admins fit
  std::vector<Group> groups_;
  std::deque<Outgoing> outgoing_;
  std::deque<Recording> recordings_;
  std::deque<Unconfirmed> unconfirmed_;
  std::map<Key, Arriving> arriving_;
  std::deque<Key> recent_, finished_;
  std::deque<Bytes> notices_;
  Peer everyone_, tower_;
  Radio radio_;
  std::unique_ptr<RadioJoin> join_;
  std::unique_ptr<Link> link_;
  bool files_ok_ = true, hold_voice_ = false;
  Result last_answer_ = Result::ok;
  uint32_t answered_at_ = 0;
  uint32_t next_ = 0, heard_ = 0, last_check_ = 0, next_people_ = 0, show_people_until_ = 0;
  uint32_t next_alarm_ = 0;
  Id alarm_{};
  Time emergency_until_ = 0;
};

std::string to_hex(const uint8_t* p, size_t n);
std::string to_hex(const Bytes& b);
std::optional<Bytes> from_hex(const std::string& s);

}  // namespace hopcell
