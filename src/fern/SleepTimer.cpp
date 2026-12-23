#include "SleepTimer.h"

#include <HalClock.h>

#include "CrossPointSettings.h"

#if !defined(SIMULATOR)
#include <esp_attr.h>
#include <esp_sleep.h>
#endif

#include <algorithm>
#include <cstdint>
#include <ctime>

namespace fern::sleeptimer {
#if defined(SIMULATOR)
// The simulator's sleep cannot wake by itself.
void begin(bool) {}
bool isWake() { return false; }
Task next() { return Task::None; }
void arm() {}
#else
namespace {
constexpr uint32_t MAGIC = 0x4645524E;
constexpr int64_t DAY = 24 * 60 * 60;

struct Record {
  uint32_t magic;
  uint32_t clockShown;
  int64_t offAt;  // UTC seconds; 0 = never
};
RTC_NOINIT_ATTR Record record;
}  // namespace

void begin(const bool clockShown) {
  record = {MAGIC, 0, 0};
  time_t now = 0;
  if (!halClock.utcNow(now)) return;
  record.clockShown = clockShown ? 1U : 0U;
  const uint32_t hours = SETTINGS.getAutoPowerOffHours();
  if (hours > 0) record.offAt = static_cast<int64_t>(now) + hours * 3600LL;
}

bool isWake() { return esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER && record.magic == MAGIC; }

Task next() {
  time_t now = 0;
  if (record.offAt > 0 && halClock.utcNow(now) && static_cast<int64_t>(now) >= record.offAt) {
    record.offAt = 0;
    record.clockShown = 0;
    return Task::PowerOff;
  }
  return record.clockShown ? Task::Clock : Task::None;
}

void arm() {
  if (record.magic != MAGIC || (!record.clockShown && record.offAt == 0)) return;
  time_t now = 0;
  int64_t seconds = 60;
  if (halClock.utcNow(now)) {
    seconds = record.offAt > 0 ? std::clamp<int64_t>(record.offAt - now, 1, DAY) : DAY;
    // Just past the turn of the minute, so the new minute is the one drawn.
    if (record.clockShown) seconds = std::min<int64_t>(seconds, 60 - now % 60 + 1);
  }
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(seconds) * 1000000ULL);
}
#endif
}  // namespace fern::sleeptimer
