// The neighbour link (specification 5.16): a box at home, such as a YourBook box, reaches the box of a neighbour
// through the two home radios and the towers between them. Calls, backups and a shared library go that way.
//
//   box --- home WiFi ---> home radio --- HaLow ---> tower(s) --- HaLow ---> home radio --- home WiFi ---> box
//
// It is HaLow only: nothing here ever goes to LoRa. The packets are already locked by the boxes. No radio or tower can
// read them, and none of them knows an internet address. They are named like everything else here: by who sends them.
//
// Three people have to agree: both neighbours add each other on their own radio, and the owner of each tower on the way
// turns it on for that tower. All of it is off at first.
#pragma once
#include "hopcell/node.h"

namespace hopcell {

// In the home radio. Household (home.h) talks to the box, and gives this what it says.
class Neighbours {
 public:
  static constexpr size_t max_people = 8;
  static constexpr uint32_t hello_every = 60, answer_after = 5, gone_after = 150;
  // What the box is told about each neighbour. Only for `ready` does anything go out.
  enum class State : uint8_t { silent = 0, ready = 1, tower_off = 2, tower_rests = 3, away = 4 };

  Neighbours(Storage& s, RadioNode& node, Print print);
  void load();
  void command(std::string rest);  // what follows "neighbours"
  bool on() const { return on_; }

  // The code that the owner types into the box once. The box proves that it has it, and never sends it.
  static Bytes proof(const std::string& code, const Arr<16>& challenge);
  bool good(const Arr<16>& challenge, const Bytes& proof) const;

  void box_here(bool yes);
  Bytes list() const;                 // for the box: who the neighbours are
  void from_box(const Bytes& body);   // the neighbour 16, NeighbourStep, a packet
  std::function<void(const Bytes& body)> to_box;  // the same form
  std::function<void()> on_off;       // it was turned off, or has a new code: the box has to go
  void tick(uint32_t seconds);

 private:
  struct Person { Id id{}; std::string name; State state = State::silent; uint32_t heard = 0, next = 0, said = 0; };
  void received(NeighbourStep step, const Id& from, const Bytes& body);
  void hello(Person& p, bool here);
  void bye();
  Person* find(const Id& id);
  bool save(bool on, const std::string& code, const std::vector<Person>& people);
  static std::string new_code();

  Storage& storage_;
  RadioNode& node_;
  Print print_;
  bool on_ = false, box_ = false, linked_ = false;
  std::string code_;
  std::vector<Person> people_;
  uint32_t seconds_ = 0;
};

}  // namespace hopcell
