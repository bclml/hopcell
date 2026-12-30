// The wires to the LoRa board: MeshCore's KISS frames, its settings, and giving it a new program.
#include "hopcell/lora.h"

#include <algorithm>

namespace hopcell {

static constexpr uint8_t FEND = 0xC0, FESC = 0xDB, TFEND = 0xDC, TFESC = 0xDD;
static constexpr uint8_t data_frame = 0, hardware = 6;

static void le32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back(uint8_t(v >> (8 * i))); }

bool LoraSettings::allowed() const {
  // The limits come first. With a huge number, the sums would start again from zero and pass.
  return bandwidth_hz >= 7800 && bandwidth_hz <= 500000 && khz <= 928000 - bandwidth_hz / 2000 && khz >= 902000 + bandwidth_hz / 2000 &&
         spreading >= 5 && spreading <= 12 && coding >= 5 && coding <= 8 && power_dbm <= 22;
}
// Semtech's formula, with MeshCore's 16 symbols of preamble.
uint32_t LoraSettings::airtime_ms(size_t bytes) const {
  const uint32_t symbol_us = uint32_t((uint64_t(1000000) << spreading) / bandwidth_hz);
  const int slow = symbol_us > 16000 ? 1 : 0, bits = 8 * int(bytes) - 4 * spreading + 28 + 16, each = 4 * (spreading - 2 * slow);
  const uint32_t body = 8 + uint32_t(bits > 0 ? (bits + each - 1) / each : 0) * coding;
  return uint32_t((uint64_t(4 * (16 + body) + 17) * symbol_us) / 4000);
}

Bytes LoraSettings::encode() const {
  Writer w;
  w.u32(khz);
  w.u32(bandwidth_hz);
  w.u8(spreading);
  w.u8(coding);
  w.u8(power_dbm);
  return w.out;
}
LoraSettings LoraSettings::decode(const Bytes& b) {
  Reader r(b);
  LoraSettings s;
  s.khz = r.u32();
  s.bandwidth_hz = r.u32();
  s.spreading = r.u8();
  s.coding = r.u8();
  s.power_dbm = r.u8();
  return r.done() && s.allowed() ? s : LoraSettings{};
}

Bytes LoraModem::frame(uint8_t type, const Bytes& body) {
  Bytes b{FEND, type};
  for (uint8_t c : body) {
    if (c == FEND) { b.push_back(FESC); b.push_back(TFEND); }
    else if (c == FESC) { b.push_back(FESC); b.push_back(TFESC); }
    else b.push_back(c);
  }
  b.push_back(FEND);
  return b;
}

void LoraModem::send(const Bytes& packet) {
  if (packet.empty() || packet.size() > 255 || waiting_.size() >= max_waiting) return;
  waiting_.push_back(packet);
  next();
}

void LoraModem::next() {
  // Nothing goes out until the radio has confirmed its frequency and power.
  // One thing at a time: while the board writes a piece of its new program, it doesn't listen.
  if (busy_ || giving_ || !told_ || !answered_) return;
  if (waiting_.empty()) { give(); return; }
  // A modem that restarts goes back to a frequency that isn't allowed here, and doesn't say so. So
  // it is asked again just before every packet.
  if (!checked_) {
    if (check_at_ && seconds_ - check_at_ < 2) return;
    check_at_ = seconds_ ? seconds_ : 1;
    write_(frame(hardware, {0x0B}));
    return;
  }
  checked_ = false;
  check_at_ = 0;
  busy_ = true;
  busy_since_ = seconds_;
  stats_.sent++;
  stats_.sent_ms += settings_.airtime_ms(waiting_.front().size());
  write_(frame(data_frame, waiting_.front()));
  waiting_.pop_front();
}

void LoraModem::tick(uint32_t seconds) {
  seconds_ = seconds;
  if (busy_ && seconds_ - busy_since_ > 15) busy_ = false;
  // Asked again every 30 seconds, since the modem forgets when it restarts.
  if (giving_ && seconds_ - given_at_ > 3) {
    giving_ = false;
    if (++silent_ > 20) failed();
  }
  if (giving_) return;
  if (!told_ || seconds_ - asked_ >= (answered_ ? 30u : 3u)) {
    told_ = true;
    asked_ = seconds_;
    Bytes b{0x09};
    le32(b, settings_.khz * 1000);
    le32(b, settings_.bandwidth_hz);
    b.push_back(settings_.spreading);
    b.push_back(settings_.coding);
    write_(frame(hardware, b));
    write_(frame(hardware, {0x0A, settings_.power_dbm}));
    write_(frame(hardware, {0x0B}));  // read them back
  }
  if (answered_ && seconds_ - answer_at_ > 95) answered_ = false;
  if (wanted_ && seconds_ - wanted_at_ > 60) wanted_ = false;
  if (wanted_ && answered_ && !busy_) write_(frame(hardware, {0x10}));
  next();
}

void LoraModem::read(const uint8_t* data, size_t n) {
  for (size_t i = 0; i < n; i++) {
    const uint8_t c = data[i];
    if (c == FEND) {
      if (!in_.empty() && !too_long_) take(in_);
      in_.clear();
      escaped_ = too_long_ = false;
    } else if (escaped_) {
      in_.push_back(c == TFEND ? FEND : c == TFESC ? FESC : c);
      escaped_ = false;
    } else if (c == FESC) {
      escaped_ = true;
    } else if (in_.size() < 520) {
      in_.push_back(c);
    } else {
      too_long_ = true;
    }
  }
}

void LoraModem::count(int snr) {
  stats_.heard++;
  stats_.heard_ms += settings_.airtime_ms(last_.size());
  stats_.rssi = rssi_;
  stats_.snr_times_4 = snr;
}

// --- The board's own program ---

static uint32_t crc32(const Bytes& b) {
  uint32_t c = 0xFFFFFFFF;
  for (uint8_t x : b) {
    c ^= x;
    for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0);
  }
  return ~c;
}

void LoraModem::say(uint8_t what, const Bytes& body) {
  Bytes b{0x60, 'H', 'C', what};
  b.insert(b.end(), body.begin(), body.end());
  giving_ = true;
  given_at_ = seconds_;
  write_(frame(hardware, b));
}

void LoraModem::give() {
  if (!program_.data || !program_.size || step_ == Step::done || step_ == Step::by_usb || seconds_ < wait_until_) return;
  if (step_ == Step::sending || step_ == Step::finishing) {
    if (held_) return;
    if (step_ == Step::finishing) return say(3, {});
    const uint32_t n = std::min<uint32_t>(128, program_.size - given_);
    Bytes piece;
    le32(piece, given_);
    piece.insert(piece.end(), program_.data + given_, program_.data + given_ + n);
    Bytes b;
    le32(b, crc32(piece));
    b.insert(b.end(), piece.begin(), piece.end());
    return say(2, b);
  }
  // It asks first, also after the board has started again.
  say(0, {});
}

void LoraModem::failed() {
  silent_ = 0;
  given_ = 0;
  tries_++;
  step_ = Step::failed;
  wait_until_ = seconds_ + (tries_ < 3 ? 600 : 24 * 3600);  // writing wears the board out
  if (on_board) on_board("The LoRa board's update didn't work. It is tried again later.");
}

void LoraModem::answer(const Bytes& f) {
  giving_ = false;
  if (f[1] == 0xF1) {
    // MeshCore's own modem doesn't know what was asked.
    if (step_ == Step::sending || step_ == Step::finishing) return failed();
    step_ = Step::by_usb;
    return;
  }
  if (f.size() != 10 || f[2] != 'H' || f[3] != 'C') return;
  silent_ = 0;
  answer_at_ = seconds_;
  const uint8_t what = f[4];
  const bool good = f[5] == 0;
  const uint32_t number = uint32_t(f[6]) | uint32_t(f[7]) << 8 | uint32_t(f[8]) << 16 | uint32_t(f[9]) << 24;
  if (what == 0) {
    if (step_ == Step::sending || step_ == Step::finishing) return;
    board_version_ = number;
    if (number >= program_.version) {
      if (step_ == Step::restarting && on_board) on_board("The LoRa board now has version " + std::to_string(number) + ".");
      step_ = Step::done;
      return;
    }
    if (step_ == Step::restarting) return failed();
    if (held_) { wait_until_ = seconds_ + 60; return; }
    Bytes b;
    le32(b, program_.version);
    le32(b, program_.size);
    b.insert(b.end(), program_.hash.begin(), program_.hash.end());
    say(1, b);
  } else if (what == 1) {
    if (!good) return failed();
    given_ = 0;
    step_ = Step::sending;
    if (on_board) on_board("The LoRa board is getting version " + std::to_string(program_.version) + ".");
  } else if (what == 2 && step_ == Step::sending) {
    if (!good || number > program_.size) return failed();  // it has started again in between
    given_ = number;
    if (given_ == program_.size) step_ = Step::finishing;
  } else if (what == 3 && step_ == Step::finishing) {
    if (!good) return failed();
    // It writes the program in its place, which takes about 15 seconds, and forgets the frequency.
    step_ = Step::restarting;
    wait_until_ = seconds_ + 20;
    told_ = answered_ = checked_ = false;
    asked_ = seconds_;
  }
}

std::string LoraModem::board() const {
  if (!program_.data || !program_.size) return "";
  const std::string to = std::to_string(program_.version);
  switch (step_) {
    case Step::done: return "Version " + std::to_string(board_version_);
    case Step::by_usb: return "Needs its new file once, over its own USB plug. After that the tower updates it.";
    case Step::sending:
    case Step::finishing: return "Getting version " + to + ": " + std::to_string(uint64_t(given_) * 100 / program_.size) + "%";
    case Step::restarting: return "Starting version " + to;
    case Step::failed: return "Version " + to + " didn't go on. It is tried again later";
    default: return "";
  }
}

void LoraModem::take(const Bytes& f) {
  if (f[0] == data_frame) {
    // Its signal strength comes straight after it.
    rssi_ = 0;
    if (!last_.empty()) { count(0); heard_(last_, 0); }
    last_.assign(f.begin() + 1, f.end());
    if (last_.size() > 255) last_.clear();
    return;
  }
  if (f[0] != hardware || f.size() < 2) return;
  if (giving_ && (f[1] == 0xE0 || (f[1] == 0xF1 && f.size() >= 3 && f[2] == 5))) {
    answer(f);
    next();
  } else if (f[1] == 0xF9 && f.size() >= 4) {
    rssi_ = int8_t(f[3]);
    if (!last_.empty()) { count(int8_t(f[2])); heard_(last_, int8_t(f[2])); }
    last_.clear();
  } else if (f[1] == 0x90 && f.size() >= 4) {
    stats_.noise = int16_t(uint16_t(f[2] | f[3] << 8));
  } else if (f[1] == 0x8B && f.size() >= 12) {
    Bytes want;
    le32(want, settings_.khz * 1000);
    le32(want, settings_.bandwidth_hz);
    want.push_back(settings_.spreading);
    want.push_back(settings_.coding);
    const Bytes got(f.begin() + 2, f.begin() + 12);
    // The modem keeps the frequency as a decimal number, so it can come back a few Hz off.
    const uint32_t hz = uint32_t(got[0]) | uint32_t(got[1]) << 8 | uint32_t(got[2]) << 16 | uint32_t(got[3]) << 24;
    const uint32_t off = hz > settings_.khz * 1000 ? hz - settings_.khz * 1000 : settings_.khz * 1000 - hz;
    answered_ = off <= 200 && std::equal(got.begin() + 4, got.end(), want.begin() + 4);
    checked_ = answered_;
    if (answered_) answer_at_ = seconds_;
    else check_at_ = 0;
    next();
  } else if (f[1] == 0xF8 || (f[1] == 0xF1 && f.size() >= 3 && f[2] == 7)) {
    busy_ = false;
    next();
  }
}

}  // namespace hopcell
