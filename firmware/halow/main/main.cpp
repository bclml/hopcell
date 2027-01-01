// Connects the tower or radio program (core/) to the board: HaLow, Bluetooth, flash, USB, and
// whatever people have wired to the pins. One program for both, so towers can pass updates on to
// radios.
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <sys/time.h>

#include "bluetooth.h"
#include "board.h"
#include "bootloader_random.h"
#include "driver/uart.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_ota_ops.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "halow_link.h"
#include "home_wifi.h"
#include "hopcell/handset.h"
#include "hopcell/parts.h"
#include "hopcell/advert.h"
#include "hopcell/scout.h"
#include "mbedtls/sha256.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "nvs_sec_provider.h"
#include "sound.h"

// firmware/lora, put in by CMakeLists.txt. Only a few letters if there is none.
extern const uint8_t lora_program[] asm("_binary_lora_bin_start");
extern const uint8_t lora_program_end[] asm("_binary_lora_bin_end");

using namespace hopcell;

#ifndef CONFIG_MM_BCF_FILE
#define CONFIG_MM_BCF_FILE ""
#endif

// The build fails here for anything not certified in Canada.
static_assert(canada::certified_halow(CONFIG_MM_BCF_FILE),
              "NOT CERTIFIED IN CANADA: this HaLow module is not in core/include/hopcell/canada.h");
static_assert(canada::same_text(CONFIG_IDF_TARGET, "esp32s3"),
              "NOT CERTIFIED IN CANADA: this processor is not in core/include/hopcell/canada.h");
static_assert(canada::allowed_channel(CONFIG_HOPCELL_CHANNEL),
              "NOT CERTIFIED IN CANADA: this channel is not in core/include/hopcell/canada.h");

class Flash : public Storage {
 public:
  explicit Flash(nvs_handle_t h) : nvs_(h) {}
  std::optional<Bytes> get(const char* name) override {
    size_t size = 0;
    esp_err_t e = nvs_get_blob(nvs_, name, nullptr, &size);
    if (e == ESP_ERR_NVS_NOT_FOUND) return std::nullopt;
    // A read error must not look like "nothing saved": that could forget a ban.
    ESP_ERROR_CHECK(e);
    Bytes b(size);
    if (size) ESP_ERROR_CHECK(nvs_get_blob(nvs_, name, b.data(), &size));
    return b;
  }
  bool put(const char* name, const Bytes& value) override {
    static const uint8_t none = 0;
    return nvs_set_blob(nvs_, name, value.empty() ? &none : value.data(), value.size()) == ESP_OK && nvs_commit(nvs_) == ESP_OK;
  }

 private:
  nvs_handle_t nvs_;
};

// The two places for programs. The running one is never written to.
class Slots : public Programs {
 public:
  Bytes read_running(uint32_t at, size_t n) override {
    Bytes b(n);
    if (esp_partition_read(esp_ota_get_running_partition(), at, b.data(), n) != ESP_OK) b.clear();
    return b;
  }
  Arr<32> hash_running(uint32_t size) override { return hash(esp_ota_get_running_partition(), size); }
  bool begin(uint32_t size) override {
    next_ = esp_ota_get_next_update_partition(nullptr);
    return next_ && size <= next_->size;
  }
  bool write(uint32_t at, const Bytes& data) override {
    // Pieces come in order. Each part is erased when the first piece of it arrives.
    for (uint32_t s = (at + 4095) / 4096 * 4096; s < at + data.size(); s += 4096)
      if (esp_partition_erase_range(next_, s, 4096) != ESP_OK) return false;
    return esp_partition_write(next_, at, data.data(), data.size()) == ESP_OK;
  }
  Bytes read_written(uint32_t at, size_t n) override {
    Bytes b(n);
    if (!other() || esp_partition_read(other(), at, b.data(), n) != ESP_OK) b.clear();
    return b;
  }
  Arr<32> hash_written(uint32_t size) override { return hash(other(), size); }
  bool use_written() override { return esp_ota_set_boot_partition(other()) == ESP_OK; }

 private:
  // Also after a restart, when an update has been waiting here.
  const esp_partition_t* other() { return next_ ? next_ : next_ = esp_ota_get_next_update_partition(nullptr); }
  static Arr<32> hash(const esp_partition_t* p, uint32_t size) {
    Arr<32> out{};
    if (!p || size > p->size) return out;
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    Bytes b(4096);
    bool good = true;
    for (uint32_t at = 0; at < size && good; at += 4096) {
      const size_t n = std::min<uint32_t>(4096, size - at);
      good = esp_partition_read(p, at, b.data(), n) == ESP_OK;
      mbedtls_sha256_update(&c, b.data(), n);
    }
    if (good) mbedtls_sha256_finish(&c, out.data());
    mbedtls_sha256_free(&c);
    return out;
  }
  const esp_partition_t* next_ = nullptr;
};

// Everything from other tasks arrives here, and one loop does all the work.
struct Event {
  enum Type : uint8_t { halow, app, app_link, live, found } type;
  uint8_t from[6];
  bool flag;  // halow: through the uplink. app_link: connected. found: one of ours
  uint16_t size;
  uint8_t data[];
};
static QueueHandle_t inbox;

static void post(Event::Type type, const uint8_t* from, bool flag, const uint8_t* data, size_t size) {
  if (size > 1400) return;
  auto* e = static_cast<Event*>(malloc(sizeof(Event) + size));
  if (!e) return;
  e->type = type;
  e->flag = flag;
  e->size = uint16_t(size);
  if (from) memcpy(e->from, from, 6);
  if (size) memcpy(e->data, data, size);
  if (xQueueSend(inbox, &e, 0) != pdTRUE) free(e);
}
static void on_frame(bool via_uplink, const uint8_t from[6], const uint8_t* data, size_t size) { post(Event::halow, from, via_uplink, data, size); }
static void on_found(const halow_network* n) {
  Bytes d{uint8_t(int8_t(n->rssi)), uint8_t(int8_t(n->noise)), n->width_mhz, uint8_t(n->khz), uint8_t(n->khz >> 8), uint8_t(n->khz >> 16)};
  if (n->ours) { const Bytes a = from_elements(n->elements, n->elements_size); d.insert(d.end(), a.begin(), a.end()); }
  post(Event::found, n->mac, n->ours, d.data(), d.size());
}
static void on_app_write(const uint8_t* data, size_t size) { post(Event::app, nullptr, false, data, size); }
static void on_app_link(bool connected) { post(Event::app_link, nullptr, connected, nullptr, 0); }

// An address is 6 bytes, or 'U' and 6 bytes for the tower that this tower has joined.
static void send(const Peer& to, const Bytes& packet) {
  const bool up = to.size() == 7;
  if (up || to.size() == 6) halow_send(up, reinterpret_cast<const uint8_t*>(to.data()) + up, packet.data(), packet.size());
}

static std::deque<Bytes> to_phone;
static void send_app(const Bytes& b) {
  // One phone can't keep up with everything. The oldest is dropped.
  if (to_phone.size() >= 400) to_phone.pop_front();
  to_phone.push_back(b);
}

// The key lock. A secret in the chip, which can't be read or removed, scrambles everything saved. It
// is only ever made by typing the command over USB: never call nvs_flash_init(), which makes one.
static bool locked = false;

static esp_err_t open_storage() {
  nvs_sec_cfg_t cfg;
  const esp_err_t e = nvs_flash_read_security_cfg_v2(nvs_flash_get_default_security_scheme(), &cfg);
  if (e == ESP_ERR_NVS_SEC_HMAC_KEY_NOT_FOUND) return nvs_flash_init_partition(NVS_DEFAULT_PART_NAME);
  if (e != ESP_OK) return e;
  locked = true;
  const esp_err_t opened = nvs_flash_secure_init_partition(NVS_DEFAULT_PART_NAME, &cfg);
  memset(&cfg, 0, sizeof(cfg));
  return opened;
}

static void lock_command(const std::string& line) {
  if (locked) { printf("The key lock is on.\n"); return; }
  if (line != "lock forever") {
    printf("The key lock is off. It stops a plain copy of this board's key.\n"
           "It is PERMANENT for this chip, and nobody has tried it on a real board yet. Use a spare one first.\n"
           "It erases everything saved here, bans and keys too, and the board starts again as new.\n"
           "To turn it on, type: lock forever\n");
    return;
  }
  // Erased first: if the power fails now, the board is only empty, not half locked.
  nvs_flash_deinit();
  if (nvs_flash_erase() != ESP_OK) { printf("NOT LOCKED: the memory couldn't be erased. Restarting.\n"); esp_restart(); }
  nvs_sec_cfg_t cfg;
  const esp_err_t e = nvs_flash_generate_keys_v2(nvs_flash_get_default_security_scheme(), &cfg);
  memset(&cfg, 0, sizeof(cfg));
  printf(e == ESP_OK ? "The key lock is on. Restarting as a new board.\n" : "NOT LOCKED: the chip refused. Restarting as a new board.\n");
  vTaskDelay(pdMS_TO_TICKS(300));
  esp_restart();
}

// For a board whose owner lost the radio that it is locked to.
static void erase_everything() {
  printf("Erasing everything. Restarting as a new board.\n");
  nvs_flash_deinit();
  if (nvs_flash_erase() != ESP_OK) printf("NOT ERASED: the memory couldn't be erased.\n");
  vTaskDelay(pdMS_TO_TICKS(300));
  esp_restart();
}

static constexpr uint64_t nap = 10ull * 60 * 1000000;

extern "C" void app_main() {
  // The chip only makes truly random numbers with a radio on or with this turned on. Every key
  // depends on it, so it stays on until Bluetooth has taken over.
  bootloader_random_enable();
  if (!crypto_init()) { printf("Cryptography failed to start.\n"); return; }

  // If the flash is damaged, stop. Erasing it here would forget bans.
  if (open_storage() != ESP_OK) { printf("The saved data can't be read. The radio stays off.\n"); return; }
  nvs_handle_t handle;
  ESP_ERROR_CHECK(nvs_open("hopcell", NVS_READWRITE, &handle));
  static Flash flash(handle);

  HardwareId hardware{};
  ESP_ERROR_CHECK(esp_efuse_mac_get_default(hardware.data()));
  const auto saved_byte = [&](const char* name, uint8_t other) {
    const auto b = flash.get(name);
    return b && b->size() == 1 ? (*b)[0] : other;
  };
  const bool is_tower = saved_byte("role", 0) == 1;
  uint8_t channel = saved_byte("channel", CONFIG_HOPCELL_CHANNEL);
  if (!canada::allowed_channel(channel)) channel = CONFIG_HOPCELL_CHANNEL;
  const auto uplink = is_tower ? flash.get("uplink") : std::nullopt;
  const bool has_uplink = uplink && uplink->size() == 6;

  std::unique_ptr<TowerPanel> panel;
  std::unique_ptr<Handset> handset;
  const Print print = [&](const std::string& line) {
    printf("%s\n", line.c_str());
    if (handset) handset->on_print(line);
    if (panel) panel->on_print(line);
  };

  const auto& module = *canada::radio_for_driver_file(CONFIG_MM_BCF_FILE);
  std::unique_ptr<TowerNode> tower;
  std::unique_ptr<RadioNode> radio;
  Node* node;
  DeviceSettings* settings;
  if (is_tower) {
    tower = std::make_unique<TowerNode>(flash, hardware, module, send, print);
    node = tower.get();
    // Waiting messages may use most of the extra memory, or a little of the ordinary kind.
    const size_t extra = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    tower->set_memory(extra ? extra / 2 : 40000);
    tower->set_width(canada::channel(channel)->width_mhz);
    if (!extra) tower->limit_map(500);  // 8 kB instead of 48
    if (has_uplink) tower->link_to(Peer("U") + Peer(6, '\xff'));
  } else {
    radio = std::make_unique<RadioNode>(flash, hardware, module, Peer(6, '\xff'), send, print);
    node = radio.get();
    radio->allow_files(heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0);
  }

  if (!heap_caps_get_total_size(MALLOC_CAP_SPIRAM)) node->set_pact_room(40 * 1024);  // a tenth of what it is with extra memory

  inbox = xQueueCreate(48, sizeof(Event*));
  ESP_ERROR_CHECK(inbox ? ESP_OK : ESP_ERR_NO_MEM);
  ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, 4096, 0, 0, nullptr, 0));

  print(std::string(is_tower ? "HopCell tower" : "HopCell radio") + ", firmware " + version_name(HOPCELL_VERSION));
  const bool ready = node->start();
  if (!ready) print("Stopped. The HaLow radio is off.");
  static Slots slots;
  if (ready) node->use_updates(slots, HOPCELL_VERSION);
  // The chip's own clock runs on through a restart or a nap, but not through a power cut. It is
  // only set from a time that was sure. A nap makes it drift, so then it only counts as close.
  if (const time_t kept = time(nullptr); ready && kept > 1767225600 && Time(kept) >= node->now()) {
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) node->guess_time(Time(kept));
    else node->set_time(Time(kept));
  }
  node->on_time = [](Time t) { const timeval v = {time_t(t), 0}; settimeofday(&v, nullptr); };

  if (is_tower) {
    panel = std::make_unique<TowerPanel>(flash, *tower, esp32s3_board, print);
    panel->halow_channel = [channel] { return int(channel); };
    panel->start();
    panel->to_app = send_app;
    settings = panel.get();
  } else {
    handset = std::make_unique<Handset>(flash, *radio, esp32s3_board, print);
    handset->start();
    handset->to_app = send_app;
    settings = handset.get();
  }

  // One radio for a whole household, if its owner turns that on.
  std::unique_ptr<Household> house;
  if (radio) {
    house = std::make_unique<Household>(flash, *radio, *handset, print);
    house->load();
    house->rssi = halow_rssi;
    house->on_wifi = [&] { home_wifi_apply(print); };
    home_wifi_use(*house);
  }

  // What this board has, for "role". A part that can answer has to: its pins alone prove nothing. Just
  // after a start, one that is silent gets the benefit of the doubt.
  std::function<bool()> lora_answers = [] { return false; };
  const auto parts_seen = [&] {
    const bool early = esp_timer_get_time() < 30ll * 1000000;
    const auto see = [&](std::initializer_list<const char*> names, bool answers) {
      for (const char* n : names) if (settings->devices.get(n)) return answers ? Seen::works : early ? Seen::not_yet : Seen::silent;
      return Seen::not_set_up;
    };
    const auto pins = [&](const char* name) { return settings->devices.get(name) ? Seen::chosen : Seen::not_set_up; };
    PartsSeen p;
    p.halow = !node->may_transmit() ? Seen::locked : halow_module() > 0 ? Seen::works : halow_module() < 0 ? Seen::silent : Seen::not_yet;
    p.lora = see({"lora"}, lora_answers());
    p.battery = see({"battery", "battery-iron"}, board_battery_millivolts() > 0);
    p.memory = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0 ? Seen::works : Seen::not_set_up;
    p.gps = see({"gps"}, board_gps_answers());
    p.mic = pins("mic");
    p.speaker = pins("speaker");
    p.emergency = pins("emergency");
    return p;
  };

  settings->box.on_wipe = erase_everything;
  std::string restart_reason;
  settings->on_restart = [&](const std::string& why) { restart_reason = why; };
  settings->on_devices = [&] { print("Restart to use the new pins. Type: restart"); };
  node->firmware_command = [&](const std::string& word, const std::string& rest) {
    const auto save = [&](const char* name, const Bytes& b) { print(flash.put(name, b) ? "Saved. Restart to use it. Type: restart" : "NOT SAVED: the memory is full or damaged."); };
    if (word == "role") {
      bool wanted = false, changes = false;
      for (const auto& l : change_role(rest, is_tower, parts_seen(), [&](bool t) { wanted = t; changes = true; })) print(l);
      if (changes) save("role", {uint8_t(wanted)});
    } else if (word == "channel" && is_tower) {
      const int c = atoi(rest.c_str());
      if (canada::allowed_channel(c)) {
        save("channel", {uint8_t(c)});
        // Going against the vote is the owner's right, but it has a price.
        if (const int voted = tower->pact().channel()) {
          tower->follow(c == voted);
          if (c != voted) print("The joined networks voted for channel " + std::to_string(voted) + ". On another one, this tower has no links to their towers.");
        }
      }
      else print("Channel " + std::to_string(channel) + ". Allowed: 44 (8 MHz wide), or 37, 39, 41, 43, 45, 47, 49 (1 MHz wide). Linked towers need the same one.");
    } else if (word == "address" && is_tower) {
      uint8_t mac[6];
      halow_address(mac);
      print(halow_running() ? "HaLow address: " + to_hex(mac, 6) : "The HaLow radio is off.");
    } else if (word == "uplink" && is_tower) {
      const auto mac = from_hex(rest);
      if (rest == "off") save("uplink", {});
      else if (mac && mac->size() == 6) save("uplink", *mac);
      else print((has_uplink ? "Joins the tower at " + to_hex(*uplink) : std::string("Doesn't join another tower")) + ". Use: uplink <the other tower's address>, or uplink off");
    } else if (house && house->command(word, rest)) {
    } else if (word == "restart") {
      restart_reason = "Asked for.";
    } else {
      return false;
    }
    return true;
  };

  // Bluetooth, the analog input and the sound parts can't run together with the random source
  // above. Once Bluetooth is on, its radio does that job.
  bootloader_random_disable();
  const std::string code = request_code(node->key());
  const bool bluetooth = bluetooth_start(("HopCell-" + code.substr(0, 4)).c_str(), settings->pin_code, on_app_write, on_app_link);
  if (!bluetooth) {
    bootloader_random_enable();
    print("Bluetooth didn't start. Sound and battery measuring are off.");
  } else {
    // Only over USB: whoever can read this is holding the radio.
    printf("Bluetooth name: HopCell-%s, pairing code: %06lu\n", code.substr(0, 4).c_str(), (unsigned long)settings->pin_code);
  }

  LoraModem modem([](const Bytes& b) { board_lora_write(b); },
                  [&](const Bytes& packet, int snr) {
                    settings->saw_lora(packet, modem.rssi(), snr, uint32_t(esp_timer_get_time() / 1000000));
                    if (handset) { handset->heard_lora(packet, snr, modem.rssi()); house->heard_lora(packet, snr, modem.rssi()); }
                    else tower->mesh_in(packet);
                  });
  modem.use(settings->lora);
  settings->on_lora = [&](const LoraSettings& s) { modem.use(s); };
  const bool has_lora = settings->devices.get("lora") != nullptr;
  // The LoRa board's own program comes inside this one, so one update carries both. Both were agreed
  // to together: a tower only runs this version once its owner said yes.
  if (has_lora && lora_program_end - lora_program > 1000) {
    BoardProgram p;
    p.version = HOPCELL_LORA_VERSION;
    p.data = lora_program;
    p.size = uint32_t(lora_program_end - lora_program);
    mbedtls_sha256(p.data, p.size, p.hash.data(), 0);
    modem.keep_updated(p);
  }
  modem.on_board = [&](const std::string& s) { print(s); };
  settings->lora_board = [&] { return modem.board(); };
  settings->lora_stats = [&] { return modem.stats(); };
  lora_answers = [&] { return modem.working(); };
  settings->lora_works = [&] { return has_lora && modem.working(); };
  if (tower && has_lora) tower->on_mesh_out = [&](const Bytes& b) { modem.send(b); };
  if (handset && has_lora) {
    house->lora_send = [&](const Bytes& b) { if (!modem.working()) return false; modem.send(b); return true; };
    // The radio can't hear itself, so the household's phones get its own packets from here.
    handset->lora_send = [&](const Bytes& b) { if (!house->lora_send(b)) return false; house->heard_lora(b, 0, 0); return true; };
  }

  // Recordings made with the radio's own microphone.
  bool emergency_recording = false, live = false;
  MessageId talk{};
  uint16_t live_number = 0;
  const auto stop_recording = [&] {
    if (!recording()) return;
    uint8_t seconds = 0;
    const Bytes sound = record_stop(seconds);
    if (!live && seconds) handset->recorded(sound, seconds, emergency_recording);
    live = emergency_recording = false;
  };
  BoardEvents events;
  events.emergency = [&] {
    if (!handset) return;
    if (recording()) stop_recording();
    handset->emergency_held();
    // Recording starts by itself. The talk button ends it, or it ends after 30 seconds.
    if (sound_has_mic()) { emergency_recording = true; record_start(nullptr); }
  };
  events.talk_down = [&] {
    if (!handset || !sound_has_mic()) return;
    if (recording()) { stop_recording(); return; }
    live = handset->talks_live();
    if (live) {
      random_bytes(talk.data(), talk.size());
      live_number = 0;
      record_start([](const Bytes& b) { post(Event::live, nullptr, false, b.data(), b.size()); });
    } else {
      record_start(nullptr);
    }
  };
  events.talk_up = [&] { if (!emergency_recording) stop_recording(); };
  events.send = [&] { if (handset) handset->send_selected(); };
  events.contact = [&] { if (handset) handset->contact_closed(); };
  events.turned_to = [&](size_t i) { if (handset) handset->turned_to(i); };
  events.turned_by = [&](int n) { if (handset) handset->turned_by(n); };
  events.lora = [&](const uint8_t* b, size_t n) { modem.read(b, n); };
  events.gps = [&](const Gps& g) {
    if (g.have_place && handset) handset->measured(g.lat, g.lon);
    const Time now = node->now();
    if (g.time > 1767225600 && (now < g.time - 2 || now > g.time + 2)) node->set_time(g.time);
  };
  events.sensor = [&](size_t i, bool closed) { settings->box.sensor(i, closed); };
  board_start(settings->devices, bluetooth, std::move(events));
  // Pins are the ones it started with: new ones need a restart.
  int port_pins[Box::max_ports] = {};
  for (size_t i = 0; i < Box::max_ports; i++)
    if (const Device* d = settings->devices.get(("relay" + std::to_string(i + 1)).c_str())) port_pins[i] = d->pins[0];
  settings->box.pin = [&](size_t i) { return port_pins[i]; };
  settings->box.on_port = [&](size_t i, Use use, bool low) { board_port(port_pins[i], i, use, low); };
  settings->box.on_relay = board_relay;
  settings->box.begin();
  if (handset) {
    handset->on_signal = board_signal;
    handset->on_sound = [](const Incoming& i) { return play(i.sound); };
    const size_t extra = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    handset->set_memory(extra ? extra / 4 : 50000);
    if (bluetooth && !sound_start(settings->devices)) print("The microphone or speaker didn't start. Check its pins.");
  }

  bool battery_low = false;  // too low to write a new program to the LoRa board
  const auto read_battery = [&] {
    const int mv = board_battery_millivolts();
    battery_low = mv && battery_percent(mv, board_battery_is_iron()) <= 40;
    settings->set_battery(mv);
    if (tower && mv) tower->set_battery(battery_percent(mv, board_battery_is_iron()));
    return mv;
  };
  // Woke up from a nap with an empty battery: sleep on until the sun has done something.
  if (const int mv = read_battery(); tower && mv && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER &&
                                     battery_percent(mv, board_battery_is_iron()) < 25) {
    printf("Battery still low. Sleeping.\n");
    esp_deep_sleep(nap);
  }

  halow_channel channels[std::size(canada::channels)];
  for (size_t i = 0; i < std::size(channels); i++) {
    const auto& c = canada::channels[i];
    channels[i] = {uint32_t(c.centre_khz) * 1000, uint8_t(c.number), uint8_t(c.width_mhz)};
  }
  halow_settings halow = {};
  halow.tower = is_tower;
  halow.tower_channel = channel;
  halow.uplink = has_uplink ? uplink->data() : nullptr;
  halow.channels = channels;
  halow.count = std::size(channels);
  halow.max_dbm = canada::max_power_dbm;
  halow.receive = on_frame;

  // Other people's towers: finding them, visiting them once, and joining those that agreed.
  std::unique_ptr<Scout> scout;
  if (tower) { scout = std::make_unique<Scout>(flash, *tower); scout->load(); }
  std::optional<Scout::Address> visiting, joined;
  halow_settings guest = halow;
  guest.tower = false;
  if (tower) tower->on_news = [&](const std::string& text) { print("news|" + text); settings->box.tell_owners(text); };
  if (ready && !node->may_transmit())
    print(std::string("The HaLow radio is off. Read the \"IC:\" number on the HaLow module (") + module.model + ") and type: label <number>");

  settings->on_listen = [&] {
    if (has_lora) {
      uint32_t tag;
      random_bytes(reinterpret_cast<uint8_t*>(&tag), 4);
      modem.send(Mesh::who_is_near(tag));
    }
    // Looking may take a tower off the air for a few seconds, so not while people are on it.
    if (ready && node->may_transmit() && (!tower || (!tower->connected() && tower->wants_radio()))) halow_scan(&halow, on_found, false);
  };

  settings->on_survey = [&] { return ready && node->may_transmit() && halow_scan(&halow, on_found, true); };

  std::string line;
  Bytes shouted;
  bool too_long = false, checked = false, wifi_begun = false;
  uint32_t last = UINT32_MAX, next_try = 0;
  for (;;) {
    Event* e = nullptr;
    // Up to 16 at a time, so buttons are never left waiting for long.
    for (int i = 0; i < 16 && xQueueReceive(inbox, &e, i ? 0 : pdMS_TO_TICKS(5)) == pdTRUE; i++) {
      const Bytes data(e->data, e->data + e->size);
      switch (e->type) {
        case Event::halow: node->receive((e->flag ? "U" : "") + Peer(reinterpret_cast<char*>(e->from), 6), data); break;
        case Event::app: handset ? handset->from_app(data) : panel->from_app(data); break;
        case Event::app_link:
          to_phone.clear();
          handset ? handset->app_connected(e->flag) : panel->app_connected(e->flag);
          break;
        case Event::found: break;
        case Event::live: if (radio && live) radio->send_live(to_everyone, talk, live_number++, Codec::opus, data); break;
      }
      if (e->type == Event::found && data.size() >= 6) {
        if (tower && data.size() > 6) tower->heard(Bytes(data.begin() + 6, data.end()));
        const int rssi = int8_t(data[0]), noise = int8_t(data[1]);
        settings->saw_network(to_hex(e->from, 6), int(data[3] | data[4] << 8 | data[5] << 16), data[2], rssi);
        if (e->flag && scout) {
          const int khz = data[3] | data[4] << 8 | data[5] << 16;
          Scout::Address a;
          std::copy(e->from, e->from + 6, a.begin());
          for (const auto& c : canada::channels) if (c.centre_khz == khz) scout->found(a, uint8_t(c.number), rssi, uint32_t(esp_timer_get_time() / 1000000));
        }
        if (e->flag) settings->saw(Method::halow, to_hex(e->from, 6), "", rssi, noise ? (rssi - noise) * 4 : 127, uint32_t(esp_timer_get_time() / 1000000));
      }
      free(e);
    }
    while (!to_phone.empty() && bluetooth_send(to_phone.front().data(), to_phone.front().size())) to_phone.pop_front();
    board_poll();
    home_wifi_poll();
    if (const uint32_t c = bluetooth_new_code()) settings->guessed(c);
    const uint32_t ms = uint32_t(esp_timer_get_time() / 1000);
    settings->box.poll(ms);
    node->poll(ms);
    if (recording() && record_full()) stop_recording();

    uint8_t typed[64];
    const int n = uart_read_bytes(UART_NUM_0, typed, sizeof(typed), 0);
    for (int i = 0; i < n; i++) {
      if (typed[i] == '\r' || typed[i] == '\n') {
        if (too_long) print("That line is too long.");
        else if (line == "lock" || line.rfind("lock ", 0) == 0) lock_command(line);  // only over USB
        else settings->usb_command(line);
        line.clear();
        too_long = false;
      } else if (line.size() < 4096) {
        line += char(typed[i]);
      } else {
        too_long = true;
      }
    }

    const uint32_t now = uint32_t(esp_timer_get_time() / 1000000);
    if (now == last) continue;
    last = now;
    node->tick(now);
    if (handset) handset->tick(now);
    if (panel) panel->tick(now);
    if (house) {
      home_wifi_tick(now);
      house->tick(now);
      // After HaLow, which matters more, has taken the memory it needs.
      if (now >= 10 && !wifi_begun) { wifi_begun = true; home_wifi_apply(print); }
    }
    if (has_lora) {
      modem.hold(battery_low || (tower ? tower->emergency_open() : radio->emergency_open()));
      modem.tick(now);
    }
    if (now % 10 == 0) read_battery();
    if (now % 5 == 0) {
      if (const int r = halow_rssi()) settings->saw(Method::halow, "linked", radio ? radio->tower_name() : "the tower this one has joined", r, 127, now);
      if (const int r = bluetooth ? bluetooth_rssi() : 0) settings->saw(Method::bluetooth, "phone", "This phone", r, 127, now);
    }
    if (now % 60 == 5) settings->set_readings(board_readings());
    if (tower && tower->shout() != shouted) {
      shouted = tower->shout();
      const auto parts = to_elements(shouted);
      const uint8_t* at[advert_parts] = {};
      uint8_t sizes[advert_parts] = {};
      for (size_t i = 0; i < parts.size(); i++) { at[i] = parts[i].data(); sizes[i] = uint8_t(parts[i].size()); }
      halow_shout(at, sizes, parts.size());
    }

    const bool want = ready && node->may_transmit() && (!tower || tower->wants_radio());
    if (halow_scanning()) {
      // Wait for it to finish.
    } else if (visiting) {
      // For a few seconds this tower is a guest on another one. Its own radios wait for it.
      if (!tower->visiting() || !want) {
        scout->visited(*visiting, tower->visited(), now);
        visiting.reset();
        halow_stop();
        next_try = now;
      }
    } else if (want && !halow_running() && now >= next_try) {
      if (!halow_start(&halow)) { node->log_event("HaLow didn't start"); next_try = now + 60; }
    } else if (!want && halow_running()) {
      halow_stop();
    } else if (scout && want && halow_running()) {
      if (scout->should_look(now)) {
        scout->looked(now);
        halow_scan(&halow, on_found, false);
      } else if (const auto place = scout->to_visit(now)) {
        halow_stop();
        guest.uplink = place->address.data();
        if (halow_start(&guest)) {
          visiting = place->address;
          tower->visit(Peer(6, '\xff'));
        } else {
          scout->visited(place->address, std::nullopt, now);
          halow_stop();
        }
      } else if (const int voted = tower->voted_channel(); voted && voted != channel) {
        print("Moving to channel " + std::to_string(voted) + ", as the joined networks voted.");
        channel = uint8_t(voted);
        tower->set_width(canada::channel(channel)->width_mhz);
        flash.put("channel", {channel});
        scout->moved(channel);
        halow.tower_channel = channel;
        halow_stop();
      } else if (const auto up = has_uplink ? std::nullopt : scout->uplink(channel); !has_uplink && up != joined) {
        joined = up;
        halow.uplink = joined ? joined->data() : nullptr;
        tower->link_to(joined ? Peer("U") + Peer(6, '\xff') : Peer());
        halow_stop();
      }
    }
    if (tower && tower->should_shut_down()) {
      print("Battery nearly empty. Sleeping, and checking it every 10 minutes.");
      tower->save_held();
      halow_stop();
      vTaskDelay(pdMS_TO_TICKS(200));
      esp_deep_sleep(nap);
    }
    // A new program that has run for a minute with its radio on is kept. If it crashes before
    // that, the board goes back to the one before.
    if (!checked && now >= 60 && ready && (!want || halow_running())) {
      checked = true;
      esp_ota_mark_app_valid_cancel_rollback();
    }
    if (node->should_restart() && !recording()) restart_reason = "To finish the update.";
    if (!restart_reason.empty()) {
      print("Restarting. " + restart_reason);
      if (tower) tower->save_held();
      while (!to_phone.empty() && bluetooth_send(to_phone.front().data(), to_phone.front().size())) to_phone.pop_front();
      vTaskDelay(pdMS_TO_TICKS(300));
      esp_restart();
    }
  }
}
