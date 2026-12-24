#include "Bluetooth.h"

#include <Arduino.h>
#include <BlePageTurner.h>
#include <Logging.h>

#include <cstring>

#include "CrossPointSettings.h"
#include "fern/Phone.h"

namespace fern::bluetooth {
namespace {
constexpr uint32_t GIVE_UP_MS = 10UL * 60UL * 1000UL;  // no iPhone near: stop asking, save the battery
constexpr uint32_t RETRY_MS = 60UL * 1000UL;
constexpr uint32_t STOP_MS = 2000;

bool pairing = false;
bool gaveUp = false;
bool failed = false;
uint32_t failedAt = 0;

bool remoteWanted() { return SETTINGS.bluetoothOn != 0 && use() == Use::Remote; }

bool remoteRadioUp() {
  const auto status = bleturner::status();
  return status.running || status.starting || status.stopping;
}

void apply() {
  nudge();
  if (use() != Use::Music || !SETTINGS.bluetoothOn) phone::stop(STOP_MS);
  if (!remoteWanted() && SETTINGS.ble.enabled) {
    SETTINGS.ble.enabled = 0;
    bleturner::switchOff();
  } else if (remoteWanted() && !phone::running()) {
    SETTINGS.ble.enabled = 1;
  }
  SETTINGS.saveToFile();
}
}  // namespace

bool available() { return phone::compiledIn(); }

Use use() {
  return SETTINGS.bluetoothUse <= static_cast<uint8_t>(Use::Remote) ? static_cast<Use>(SETTINGS.bluetoothUse)
                                                                    : Use::None;
}

bool isOn() { return available() && SETTINGS.bluetoothOn != 0 && use() != Use::None; }

void setOn(const bool on) {
  SETTINGS.bluetoothOn = on ? 1 : 0;
  apply();
}

void setUse(const Use next) {
  SETTINGS.bluetoothUse = static_cast<uint8_t>(next);
  SETTINGS.bluetoothOn = next == Use::None ? 0 : 1;
  apply();
}

void setPairing(const bool open) {
  pairing = open;
  phone::setPairing(open);
  if (open) nudge();
}

void forgetPhone() {
  if (phone::running()) phone::forget();
  SETTINGS.phoneAddr[0] = '\0';
  SETTINGS.phoneName[0] = '\0';
  SETTINGS.saveToFile();
}

void nudge() {
  gaveUp = false;
  failed = false;
}

void tick(const bool storageBusy, const bool mayStart) {
  if (!available()) return;
  char address[18];
  char name[32];
  if (phone::takePaired(address, name)) {
    strlcpy(SETTINGS.phoneAddr, address, sizeof(SETTINGS.phoneAddr));
    strlcpy(SETTINGS.phoneName, name, sizeof(SETTINGS.phoneName));
    SETTINGS.saveToFile();
    LOG_INF("BT", "iPhone paired");
  }
  if (phone::waitingMs() > GIVE_UP_MS && !pairing) gaveUp = true;
  if (!phone::running() && phone::state() == phone::State::Failed && !failed) {
    failed = true;
    failedAt = millis();
  }
  if (failed && millis() - failedAt > RETRY_MS) failed = false;

  const bool musicWanted = SETTINGS.bluetoothOn != 0 && use() == Use::Music && !storageBusy && !gaveUp &&
                           (SETTINGS.phoneAddr[0] != '\0' || pairing);
  if (!musicWanted) {
    phone::requestStop();
    // The phone may have been slow to let go when the page turner was chosen.
    if (remoteWanted() && !phone::running()) SETTINGS.ble.enabled = 1;
    return;
  }
  if (mayStart && !failed && !phone::running() && !remoteRadioUp()) phone::start(SETTINGS.phoneAddr, pairing);
}

bool beforeSleep(const uint32_t timeoutMs) { return phone::stop(timeoutMs); }

bool connected() { return phone::state() == phone::State::Connected || bleturner::status().connected; }

}  // namespace fern::bluetooth
