// One radio for a whole household, over the home's own WiFi (specification 5.15). It is an extra way to connect:
// Bluetooth and USB work as before, also on a radio that has this turned on.
//
//   phone                          home radio                       tower
//   HomeGuest  --- home WiFi --->  Household  --- its own link ---> TowerNode
//
// Each phone runs the same program as a radio (RadioNode and Handset), with its own key and name. So everything it
// sends to the tower is already locked when it leaves the phone. The home radio passes it on and can't read it, and
// it can't write in anybody's name. The tower treats each person like any other radio: see TowerNode::on_home.
//
// On the WiFi, everything goes in frames: 2 bytes for the length, high byte first, then a HomeStep and what is in it.
#pragma once
#include "hopcell/handset.h"
#include "hopcell/yourbook_link.h"

namespace hopcell {

enum class HomeStep : uint8_t {
  hello = 1,   // phone to radio: version, the person's key. Also the answer to every state, to show it is still there
  state = 2,   // radio to phone: version, flags (1: on a tower, 2: LoRa works), dBm of the tower, network owner's key,
               // tower's key, LoRa settings, tower's name
  packet = 3,  // both ways: a packet for or from the tower, locked
  lora = 4,    // phone to radio: a MeshCore packet to send. Radio to phone: snr, rssi, a packet that was heard
  sorry = 5,   // radio to phone, before it hangs up: a HomeSorry
  // For a box that uses YourBook link (yourbook_link.h), in place of hello, state and packet.
  box = 6,         // box to radio: version. The answer: version, 16 bytes that are new each time. Then box to radio:
                   // version, Neighbours::proof. After that, version again as the answer to every list
  neighbours = 7,  // radio to box: Neighbours::list
  carry = 8,       // both ways: the neighbour 16, NeighbourStep (call or rest), a packet
  friends = 9,     // box to radio: 1 to add somebody, 0 to remove them, and their radio 16. See Neighbours::from_friend
};
enum class HomeSorry : uint8_t { full = 1, off = 2, wrong_code = 3 };

// Puts frames back together. False if what comes in can't be right: hang up.
class HomeFrames {
 public:
  static constexpr size_t most = 1500;
  static Bytes wrap(HomeStep step, const Bytes& body);
  bool add(const Bytes& bytes, const std::function<void(HomeStep, const Bytes& body)>& each);
  void clear() { have_.clear(); }

 private:
  Bytes have_;
};

// In the home radio. The firmware does the WiFi itself (firmware/halow/main/home_wifi.cpp), and gives this what comes in.
class Household {
 public:
  static constexpr size_t max_people = TowerNode::max_at_home;
  static constexpr uint32_t say_every = 10, silent_timeout = 45, hello_timeout = 10;
  static constexpr int packets_per_second = 120, lora_per_minute = 40;  // for each person

  Household(Storage& s, RadioNode& node, Handset& own, Print print);
  void load();

  // What its owner chose. The password is never shown again.
  struct Wifi { bool on = false; std::string name, password; };
  const Wifi& wifi() const { return wifi_; }
  bool command(const std::string& word, std::string rest);  // "wifi ...". False if it isn't that
  std::function<void()> on_wifi;            // it was changed
  std::function<std::string()> address;     // on the home's network, or empty
  std::function<bool()> enough_memory;

  // A phone's connection. `number` is 0 to max_people - 1, and is the firmware's own.
  void opened(size_t number);
  void received(size_t number, const Bytes& bytes);
  void closed(size_t number);
  std::function<void(size_t number, const Bytes& bytes)> send;
  std::function<void(size_t number)> hang_up;  // after what was sent before it. closed() isn't called for these

  void tick(uint32_t seconds);
  void heard_lora(const Bytes& packet, int snr_times_4, int dbm) { share_lora(packet, snr_times_4, dbm, max_people); }
  std::function<bool(const Bytes&)> lora_send;  // the radio's own LoRa. False if it has none, or it doesn't work
  std::function<int()> rssi;                    // of the tower
  size_t people() const;
  const std::string& radio_name() const { return node_.name(); }
  Neighbours neighbours;

 private:
  struct Person { bool open = false, known = false, asked = false, box = false; Arr<16> challenge{}; PublicKey key{}; HomeFrames frames; uint32_t since = 0, heard = 0, second = 0, minute = 0; int packets = 0, loras = 0; };
  void on_frame(size_t number, HomeStep step, const Bytes& body);
  void leave(size_t number);
  void on_box(size_t number, const Bytes& body);
  void box_left(size_t number);
  bool many(Person& p);
  void give(size_t number, HomeStep step, const Bytes& body) { if (send) send(number, HomeFrames::wrap(step, body)); }
  Bytes state() const;
  void share_lora(const Bytes& packet, int snr, int dbm, size_t except);

  Storage& storage_;
  RadioNode& node_;
  Handset& own_;
  Print print_;
  Wifi wifi_;
  std::array<Person, max_people> people_;
  Bytes said_, listed_;
  uint32_t listed_at_ = 0;
  uint32_t seconds_ = 0, said_at_ = 0;
};

// In the phone app (app/native/home.cpp): a whole radio, except that its HaLow and LoRa are the home radio's.
class HomeGuest {
 public:
  HomeGuest(Storage& s, uint32_t version, Print print);
  bool start();  // false if what is saved can't be read or written

  void from_app(const Bytes& frame) { if (handset_) handset_->from_app(frame); }
  std::function<void(const Bytes& frame)> to_app;
  // The connection to the home radio.
  void opened();
  bool received(const Bytes& bytes);  // false: that isn't a home radio, so hang up
  void closed();
  std::function<void(const Bytes& bytes)> to_radio;
  void tick(uint32_t seconds);

  RadioNode& node() { return *node_; }
  Handset& handset() { return *handset_; }
  bool welcome() const { return welcome_; }  // the home radio answered
  std::optional<HomeSorry> sorry() const { return sorry_; }

 private:
  void give(HomeStep step, const Bytes& body) { if (open_ && to_radio) to_radio(HomeFrames::wrap(step, body)); }
  void on_state(const Bytes& body);
  void lost_way();

  Storage& storage_;
  uint32_t version_;
  Print print_, say_;  // say_: to the app as well
  std::unique_ptr<RadioNode> node_;
  std::unique_ptr<Handset> handset_;
  HomeFrames frames_;
  bool open_ = false, welcome_ = false, linked_ = false, lora_ = false, told_ = false;
  std::optional<HomeSorry> sorry_;
  PublicKey tower_{};
  uint32_t seconds_ = 0, linked_at_ = 0;
};

}  // namespace hopcell
