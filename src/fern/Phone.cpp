#include "Phone.h"

#include <HalSystem.h>

#include <cstdio>

#include "fern/Branding.h"

namespace fern::phone {

const char* readerName() {
  static const auto name = [] {
    struct {
      char text[sizeof(OS_NAME) + 6] = OS_NAME;
    } made;
    uint32_t uid = 0;
#if defined(SIMULATOR)
    uid = 9900042;
    const bool numbered = true;
#else
    const bool numbered = HalSystem::getEegoUid(uid);
#endif
    if (numbered) {
      snprintf(made.text, sizeof(made.text), OS_NAME "-%05u", static_cast<unsigned>(uid % 100000));
    }
    return made;
  }();
  return name.text;
}

}  // namespace fern::phone

#if defined(FREEINK_CAP_BLE_HID_HOST) && FREEINK_CAP_BLE_HID_HOST

#include <Arduino.h>
#include <HalMemory.h>
#include <HalPowerManager.h>
#include <Logging.h>
#include <NimBLEDevice.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <atomic>
#include <mutex>
#include <string>

namespace fern::phone {
namespace {

// The stack takes about 46 KB of internal memory; the rest is what the reader keeps for itself.
constexpr size_t START_FREE_BYTES = 46508 + 4096 + 24576;
constexpr size_t START_LARGEST_BLOCK = 24576;
constexpr uint32_t TASK_STACK = 5120;
constexpr uint16_t MTU = 185;
// Offered often at first, then at an interval Apple recommends for long waits (units of 0.625 ms).
constexpr uint16_t FAST_MIN = 32, FAST_MAX = 48, SLOW = 1636;
constexpr uint32_t FAST_MS = 30000;
constexpr uint32_t PAIR_MS = 60000;    // the person has to answer the phone's question
constexpr uint32_t SECURE_MS = 15000;  // a phone that is paired already
constexpr uint32_t KEYS_MS = 5000;
constexpr uint32_t STOP_LINK_MS = 1000;

enum class What : uint8_t { Wake, Fetch, Command };
struct Event {
  What what = What::Wake;
  uint8_t a = 0;
  uint8_t b = 0;
};

std::mutex dataMutex;  // music, known, paired*, name
ams::Track music;
char known[18] = "";
char pairedAddress[18] = "";
char pairedName[32] = "";
bool pairedPending = false;

std::mutex linkMutex;  // the connection handle against a stop from the main loop
uint16_t link = BLE_HS_CONN_HANDLE_NONE;
std::atomic<uint32_t> links{0};  // connections so far: tells a new one from the last

std::atomic<State> current{State::Off};
std::atomic<uint32_t> changes{0};
std::atomic<bool> alive{false};
std::atomic<bool> stopping{false};
std::atomic<bool> pairingAllowed{false};
std::atomic<bool> forgetWanted{false};
std::atomic<uint32_t> waitingSince{0};
QueueHandle_t queue = nullptr;

void setState(const State next) {
  if (current.exchange(next) != next) changes.fetch_add(1);
}

void post(const Event& event) {
  if (queue) xQueueSend(queue, &event, 0);
}

uint16_t linkHandle() {
  std::lock_guard<std::mutex> lock(linkMutex);
  return link;
}

void setLink(const uint16_t handle) {
  std::lock_guard<std::mutex> lock(linkMutex);
  link = handle;
}

void dropLink() {
  std::lock_guard<std::mutex> lock(linkMutex);
  if (link != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(link, BLE_ERR_REM_USER_CONN_TERM);
}

bool linked() { return linkHandle() != BLE_HS_CONN_HANDLE_NONE; }
bool goOn() { return !stopping.load() && linked(); }

class ServerCallbacks final : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, NimBLEConnInfo& info) override {
    links.fetch_add(1);
    setLink(info.getConnHandle());
    post({});
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo&, const int reason) override {
    LOG_INF("PHONE", "Disconnected (%d)", reason);
    setLink(BLE_HS_CONN_HANDLE_NONE);
    post({});
  }
};
ServerCallbacks serverCallbacks;

void takeValue(const uint8_t entity, const uint8_t attribute, const uint8_t* value, const size_t length) {
  bool used;
  {
    std::lock_guard<std::mutex> lock(dataMutex);
    used = ams::apply(music, entity, attribute, value, length, millis());
  }
  if (used) changes.fetch_add(1);
}

// On NimBLE's own task: copies, and leaves everything that waits for the phone to the link's task.
void onEntity(NimBLERemoteCharacteristic*, uint8_t* data, const size_t length, bool) {
  if (length < 3) return;
  takeValue(data[0], data[1], data + 3, length - 3);
  if (data[2] & ams::TRUNCATED) post({What::Fetch, data[0], data[1]});
}

void clearMusic() {
  std::lock_guard<std::mutex> lock(dataMutex);
  music = ams::Track{};
}

bool bringUp() {
  const auto heap = HalMemory::getInternalHeap();
  if (heap.freeBytes < START_FREE_BYTES || heap.largestBlockBytes < START_LARGEST_BLOCK) {
    LOG_ERR("PHONE", "Not enough memory: %zu free, largest %zu", heap.freeBytes, heap.largestBlockBytes);
    return false;
  }
  if (!NimBLEDevice::init(readerName())) {
    LOG_ERR("PHONE", "Bluetooth did not start");
    return false;
  }
  NimBLEDevice::setMTU(MTU);
  NimBLEDevice::setSecurityAuth(/*bonding=*/true, /*mitm=*/false, /*sc=*/true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  // The identity key too: a phone hides behind a changing address.
  NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);

  NimBLEServer* server = NimBLEDevice::createServer();
  if (!server) return false;
  server->setCallbacks(&serverCallbacks, false);
  server->advertiseOnDisconnect(false);

  // Asking for the media service is what puts the reader on the iPhone's list of devices.
  NimBLEAdvertisementData data;
  data.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  uint8_t wanted[18] = {17, 0x15};  // length, "128-bit services I am looking for"
  const NimBLEUUID uuid(ams::SERVICE);
  memcpy(wanted + 2, uuid.getValue(), 16);
  data.addData(wanted, sizeof(wanted));
  // The name does not fit beside the service in 31 bytes: a phone that looks around asks for it.
  static_assert(2 + sizeof(OS_NAME "-00000") - 1 <= 31, "the name is too long to offer");
  NimBLEAdvertisementData reply;
  reply.setName(readerName());
  auto* advertising = NimBLEDevice::getAdvertising();
  if (!advertising->setAdvertisementData(data) || !advertising->setScanResponseData(reply)) return false;
  const auto after = HalMemory::getInternalHeap();
  LOG_INF("PHONE", "Bluetooth is up: %zu free before, %zu after, largest %zu", heap.freeBytes, after.freeBytes,
          after.largestBlockBytes);
  return true;
}

void offer(const bool fast) {
  auto* advertising = NimBLEDevice::getAdvertising();
  if (advertising->isAdvertising()) advertising->stop();
  advertising->setMinInterval(fast ? FAST_MIN : SLOW);
  advertising->setMaxInterval(fast ? FAST_MAX : SLOW);
  if (!advertising->start()) LOG_ERR("PHONE", "Could not offer the reader");
}

// Encrypts the link; for a new phone this is where it asks its owner to pair.
bool secure(const uint16_t handle) {
  if (!NimBLEDevice::startSecurity(handle)) return false;
  const uint32_t started = millis();
  uint32_t encryptedAt = 0;
  const uint32_t limit = pairingAllowed.load() ? PAIR_MS : SECURE_MS;
  while (goOn() && millis() - started < limit) {
    ble_gap_conn_desc desc;
    if (ble_gap_conn_find(handle, &desc) != 0) return false;
    if (desc.sec_state.encrypted) {
      // A new phone tells its lasting address last, after the link is already encrypted.
      if (encryptedAt == 0) encryptedAt = millis();
      const bool settled = desc.sec_state.bonded && !BLE_ADDR_IS_RPA(&desc.peer_id_addr);
      if (settled) return true;
      if (millis() - encryptedAt > KEYS_MS) return false;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  return false;
}

// Is this the paired phone? A new one is taken only while the pairing page is open.
bool admit(NimBLEClient* client, const uint16_t handle) {
  ble_gap_conn_desc desc;
  if (ble_gap_conn_find(handle, &desc) != 0) return false;
  const std::string address = NimBLEAddress(desc.peer_id_addr).toString();
  {
    std::lock_guard<std::mutex> lock(dataMutex);
    if (known[0] != '\0' && address == known) return true;
  }
  if (!pairingAllowed.load()) {
    LOG_INF("PHONE", "Not the paired phone");
    ble_gap_unpair(&desc.peer_id_addr);
    return false;
  }
  char name[32] = "";
  if (auto* generic = client->getService(NimBLEUUID(static_cast<uint16_t>(0x1800)))) {
    if (auto* characteristic = generic->getCharacteristic(NimBLEUUID(static_cast<uint16_t>(0x2A00)))) {
      const NimBLEAttValue value = characteristic->readValue();
      ams::copyText(name, sizeof(name), value.data(), value.length());
    }
  }
  if (!goOn()) return false;
  std::lock_guard<std::mutex> lock(dataMutex);
  strlcpy(known, address.c_str(), sizeof(known));
  strlcpy(pairedAddress, address.c_str(), sizeof(pairedAddress));
  strlcpy(pairedName, name, sizeof(pairedName));
  pairedPending = true;
  return true;
}

struct Media {
  NimBLERemoteCharacteristic* command = nullptr;
  NimBLERemoteCharacteristic* attribute = nullptr;
};

bool findMusic(NimBLEClient* client, Media& media) {
  auto* service = client->getService(NimBLEUUID(ams::SERVICE));
  if (!service || !goOn()) return false;
  auto* update = service->getCharacteristic(NimBLEUUID(ams::ENTITY_UPDATE));
  if (!goOn()) return false;
  media.command = service->getCharacteristic(NimBLEUUID(ams::REMOTE_COMMAND));
  if (!goOn()) return false;
  media.attribute = service->getCharacteristic(NimBLEUUID(ams::ENTITY_ATTRIBUTE));
  if (!goOn() || !update || !media.command) return false;
  if (!update->subscribe(true, onEntity)) return false;
  static constexpr uint8_t PLAYER[] = {ams::PLAYER, ams::PLAYER_PLAYBACK};
  static constexpr uint8_t TRACK[] = {ams::TRACK, ams::TRACK_ARTIST, ams::TRACK_TITLE, ams::TRACK_DURATION};
  return goOn() && update->writeValue(TRACK, sizeof(TRACK), true) && goOn() &&
         update->writeValue(PLAYER, sizeof(PLAYER), true);
}

bool greet(Media& media) {
  const uint16_t handle = linkHandle();
  if (handle == BLE_HS_CONN_HANDLE_NONE) return false;
  if (!secure(handle)) {
    LOG_INF("PHONE", "The phone did not pair");
    return false;
  }
  NimBLEServer* server = NimBLEDevice::getServer();
  NimBLEClient* client = server->getClient(handle);
  if (!client || !goOn()) return false;
  client->exchangeMTU();
  if (!admit(client, handle)) return false;
  // Right after pairing the phone may need a moment before it offers its media service.
  for (int attempt = 0; attempt < 5 && goOn(); ++attempt) {
    if (attempt > 0) {
      vTaskDelay(pdMS_TO_TICKS(2000));
      if (!goOn()) return false;
      client->deleteServices();
    }
    if (findMusic(client, media)) {
      // Slow and mostly silent, within Apple's rules: 90 to 105 ms, four skips, 6 s without a word.
      if (goOn()) server->updateConnParams(handle, 72, 84, 4, 600);
      return true;
    }
  }
  LOG_ERR("PHONE", "No media service on this phone");
  return false;
}

void handle(const Event& event, const Media& media) {
  if (!goOn()) return;
  if (event.what == What::Command && media.command) {
    if (!media.command->writeValue(&event.a, 1, true)) LOG_ERR("PHONE", "Command %u failed", event.a);
  } else if (event.what == What::Fetch && media.attribute) {
    const uint8_t which[] = {event.a, event.b};
    if (!media.attribute->writeValue(which, sizeof(which), true) || !goOn()) return;
    const NimBLEAttValue value = media.attribute->readValue();
    if (value.length() > 0) takeValue(event.a, event.b, value.data(), value.length());
  }
}

void waitUntilUnlinked() {
  dropLink();
  const uint32_t started = millis();
  while (linked() && millis() - started < STOP_LINK_MS) vTaskDelay(pdMS_TO_TICKS(20));
}

void removePairing() {
  char address[18];
  {
    std::lock_guard<std::mutex> lock(dataMutex);
    strlcpy(address, known, sizeof(address));
    known[0] = '\0';
    pairedPending = false;
  }
  waitUntilUnlinked();
  for (int i = NimBLEDevice::getNumBonds() - 1; i >= 0 && address[0] != '\0'; --i) {
    const NimBLEAddress bond = NimBLEDevice::getBondedAddress(i);
    if (bond.toString() == address) NimBLEDevice::deleteBond(bond);
  }
}

void run() {
  Media media;
  bool offering = false;
  bool fast = false;
  bool greeted = false;
  uint32_t greetedLink = 0;
  uint32_t offeredAt = 0;
  while (!stopping.load()) {
    if (forgetWanted.exchange(false)) removePairing();
    const uint32_t newest = links.load();
    if (linked()) {
      offering = false;
      if (!greeted || greetedLink != newest) {
        greetedLink = newest;
        setState(State::Connecting);
        clearMusic();
        media = Media{};
        greeted = greet(media);
        if (!greeted) {
          waitUntilUnlinked();
          continue;
        }
        LOG_INF("PHONE", "Connected");
        setState(State::Connected);
      }
    } else {
      if (greeted || current.load() != State::Waiting) {
        greeted = false;
        media = Media{};
        clearMusic();
        waitingSince.store(millis());
        setState(State::Waiting);
      }
      const bool wantFast = pairingAllowed.load() || !offering || millis() - offeredAt < FAST_MS;
      if (!offering) offeredAt = millis();
      if (!offering || wantFast != fast) {
        offer(wantFast);
        offering = true;
        fast = wantFast;
      }
    }
    Event event;
    if (xQueueReceive(queue, &event, pdMS_TO_TICKS(1000)) == pdTRUE) handle(event, media);
  }
}

void taskEntry(void*) {
  bool up;
  {
    HalPowerManager::Lock fullSpeed;  // The radio may not start while the clock changes.
    up = !stopping.load() && bringUp();
  }
  if (up) run();
  if (NimBLEDevice::isInitialized()) {
    waitUntilUnlinked();
    if (NimBLEDevice::getAdvertising()->isAdvertising()) NimBLEDevice::getAdvertising()->stop();
    HalPowerManager::Lock fullSpeed;
    if (!NimBLEDevice::deinit(true)) LOG_ERR("PHONE", "Bluetooth did not stop cleanly");
  }
  setLink(BLE_HS_CONN_HANDLE_NONE);
  clearMusic();
  setState(up || stopping.load() ? State::Off : State::Failed);
  alive.store(false);
  vTaskDelete(nullptr);
}

}  // namespace

bool compiledIn() { return true; }

bool start(const char* knownPhone, const bool pairing) {
  if (alive.load()) return false;
  if (!queue) queue = xQueueCreate(12, sizeof(Event));
  if (!queue) return false;
  xQueueReset(queue);
  {
    std::lock_guard<std::mutex> lock(dataMutex);
    strlcpy(known, knownPhone, sizeof(known));
  }
  stopping.store(false);
  forgetWanted.store(false);
  pairingAllowed.store(pairing);
  waitingSince.store(millis());
  alive.store(true);
  setState(State::Starting);
  if (xTaskCreatePinnedToCore(taskEntry, "phone", TASK_STACK, nullptr, 2, nullptr, 0) != pdPASS) {
    LOG_ERR("PHONE", "OOM: task");
    alive.store(false);
    setState(State::Failed);
    return false;
  }
  return true;
}

void setPairing(const bool on) {
  if (pairingAllowed.exchange(on) != on) post({});
}

void requestStop() {
  if (!alive.load() || stopping.exchange(true)) return;
  dropLink();  // Ends whatever the task waits for.
  post({});
}

bool stop(const uint32_t timeoutMs) {
  requestStop();
  const uint32_t started = millis();
  while (alive.load()) {
    if (millis() - started >= timeoutMs) return false;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  return true;
}

bool running() { return alive.load(); }
State state() { return current.load(); }
uint32_t revision() { return changes.load(); }

ams::Track track() {
  std::lock_guard<std::mutex> lock(dataMutex);
  return music;
}

void send(const ams::Command command) {
  if (current.load() == State::Connected) post({What::Command, static_cast<uint8_t>(command), 0});
}

uint32_t waitingMs() { return current.load() == State::Waiting ? millis() - waitingSince.load() : 0; }

bool takePaired(char (&address)[18], char (&name)[32]) {
  std::lock_guard<std::mutex> lock(dataMutex);
  if (!pairedPending) return false;
  pairedPending = false;
  memcpy(address, pairedAddress, sizeof(address));
  memcpy(name, pairedName, sizeof(name));
  return true;
}

void forget() {
  forgetWanted.store(true);
  post({});
}

}  // namespace fern::phone

#elif defined(SIMULATOR)

// A pretend phone for the simulator: FERN_PHONE="title|artist|elapsed|duration|playing" connects one,
// FERN_PHONE="" offers the reader and nobody comes.
#include <Arduino.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace fern::phone {
namespace {
bool alive = false;
bool pairingOpen = false;
bool knownPhone = false;
bool pairedPending = false;
uint32_t startedAt = 0;
uint32_t changes = 0;
State current = State::Off;
ams::Track music;

void load() {
  const char* text = getenv("FERN_PHONE");
  std::string rest = text ? text : "";
  std::string part[5];
  for (auto& p : part) {
    const size_t bar = rest.find('|');
    p = rest.substr(0, bar);
    rest = bar == std::string::npos ? "" : rest.substr(bar + 1);
  }
  const auto put = [](const uint8_t entity, const uint8_t attribute, const std::string& value) {
    ams::apply(music, entity, attribute, reinterpret_cast<const uint8_t*>(value.data()), value.size(), millis());
  };
  put(ams::TRACK, ams::TRACK_TITLE, part[0]);
  put(ams::TRACK, ams::TRACK_ARTIST, part[1]);
  put(ams::TRACK, ams::TRACK_DURATION, part[3]);
  put(ams::PLAYER, ams::PLAYER_PLAYBACK, part[4] + ",1.0," + part[2]);
}

void step() {
  if (!alive) return;
  const char* text = getenv("FERN_PHONE");
  const bool present = text && text[0] != '\0' && (knownPhone || pairingOpen);
  const State next = millis() - startedAt < 600 ? State::Starting : present ? State::Connected : State::Waiting;
  if (next == current) return;
  current = next;
  ++changes;
  if (current == State::Connected) {
    pairedPending = !knownPhone;
    knownPhone = true;
    load();
  }
}
}  // namespace

bool compiledIn() { return true; }
bool start(const char* phone, const bool pairing) {
  if (alive) return false;
  alive = true;
  knownPhone = phone[0] != '\0';
  pairingOpen = pairing;
  startedAt = millis();
  current = State::Starting;
  ++changes;
  printf("[PHONE] start pairing=%d known=%d\n", pairing, knownPhone);
  return true;
}
void setPairing(const bool on) { pairingOpen = on; }
void requestStop() {
  if (!alive) return;
  alive = false;
  current = State::Off;
  music = ams::Track{};
  ++changes;
  printf("[PHONE] stop\n");
}
bool stop(uint32_t) {
  requestStop();
  return true;
}
bool running() { return alive; }
State state() {
  step();
  return current;
}
uint32_t revision() {
  step();
  return changes;
}
ams::Track track() { return music; }
void send(const ams::Command command) {
  printf("[PHONE] command %u\n", static_cast<unsigned>(command));
  if (command == ams::Command::TogglePlayPause) {
    music.elapsed = ams::elapsedAt(music, millis());
    music.atMs = millis();
    music.playing = !music.playing;
    ++changes;
  }
}
uint32_t waitingMs() { return current == State::Waiting ? millis() - startedAt : 0; }
bool takePaired(char (&address)[18], char (&name)[32]) {
  if (!pairedPending) return false;
  pairedPending = false;
  snprintf(address, sizeof(address), "00:00:00:00:00:01");
  snprintf(name, sizeof(name), "Test iPhone");
  return true;
}
void forget() {
  knownPhone = false;
  current = State::Waiting;
  music = ams::Track{};
  ++changes;
  printf("[PHONE] forget\n");
}
}  // namespace fern::phone

#else

namespace fern::phone {
bool compiledIn() { return false; }
bool start(const char*, bool) { return false; }
void setPairing(bool) {}
void requestStop() {}
bool stop(uint32_t) { return true; }
bool running() { return false; }
State state() { return State::Off; }
uint32_t revision() { return 0; }
ams::Track track() { return {}; }
void send(ams::Command) {}
uint32_t waitingMs() { return 0; }
bool takePaired(char (&)[18], char (&)[32]) { return false; }
void forget() {}
}  // namespace fern::phone

#endif
