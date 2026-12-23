#include "SleepTimer.h"

#include <HalClock.h>
#include <Logging.h>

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
void begin(Redraw) {}
void drew(const tm&) {}
bool isWake() { return false; }
Task next() { return Task::None; }
void arm() {}
#else
namespace {
constexpr uint32_t MAGIC = 0x4645524E;
constexpr int64_t DAY = 24 * 60 * 60;

struct Record {
  uint32_t magic;
  uint32_t redraw;
  int64_t offAt;  // UTC seconds; 0 = never
  int32_t shown;     // what the screen shows, see showing()
  int32_t armedFor;  // seconds of the current sleep; 0 = clock unread when it began
  int64_t armedAt;   // UTC seconds
};
RTC_NOINIT_ATTR Record record;

int32_t showing(const tm& local) { return (local.tm_yday * 24 + local.tm_hour) * 60 + local.tm_min; }
}  // namespace

void begin(const Redraw redraw) {
  record = {MAGIC, 0, 0, record.shown, 0, 0};
  time_t now = 0;
  if (!halClock.utcNow(now)) return;
  record.redraw = static_cast<uint32_t>(redraw);
  const uint32_t hours = SETTINGS.getAutoPowerOffHours();
  if (hours > 0) record.offAt = static_cast<int64_t>(now) + hours * 3600LL;
}

void drew(const tm& local) { record.shown = showing(local); }

bool isWake() { return esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER && record.magic == MAGIC; }

Task next() {
  time_t now = 0;
  if (record.armedFor > 0 && halClock.utcNow(now) && now - record.armedAt < record.armedFor / 2) {
    // The clock did not move while the reader slept. Waking on would only drain the battery.
    LOG_ERR("SLP", "Clock stands still; no more timed wakes");
    record.redraw = 0;
    record.offAt = 0;
    return Task::None;
  }
  if (record.offAt > 0 && halClock.utcNow(now) && static_cast<int64_t>(now) >= record.offAt) {
    record.offAt = 0;
    record.redraw = 0;
    return Task::PowerOff;
  }
  if (!record.redraw) return Task::None;
  tm local{};
  if (!halClock.localTime(local)) return Task::None;
  constexpr int32_t DAY_MINUTES = 24 * 60;
  const int32_t current = showing(local);
  const bool same = record.redraw == static_cast<uint32_t>(Redraw::Day)
                        ? current / DAY_MINUTES == record.shown / DAY_MINUTES
                        : current == record.shown;
  LOG_INF("SLP", "Timed wake: shows %d, now %d", static_cast<int>(record.shown), static_cast<int>(current));
  return same ? Task::None : Task::Redraw;
}

void arm() {
  if (record.magic != MAGIC || (!record.redraw && record.offAt == 0)) return;
  time_t now = 0;
  int64_t seconds = 60;
  record.armedFor = 0;
  const bool known = halClock.utcNow(now);
  if (known) {
    seconds = record.offAt > 0 ? std::clamp<int64_t>(record.offAt - now, 1, DAY) : DAY;
    // Just past the turn of the minute, so the new minute is the one drawn.
    if (record.redraw == static_cast<uint32_t>(Redraw::Minute)) seconds = std::min<int64_t>(seconds, 60 - now % 60 + 1);
    tm local{};
    if (record.redraw == static_cast<uint32_t>(Redraw::Day) && halClock.localTime(local)) {
      // The sleep timer can run a few percent slow or fast over a day, so check again an hour before midnight.
      const int64_t left = DAY - (local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec);
      seconds = std::min<int64_t>(seconds, left > 2 * 3600 ? left - 3600 : left + 5);
    }
  }
  if (known) {
    record.armedAt = now;
    record.armedFor = static_cast<int32_t>(seconds);
  }
  LOG_INF("SLP", "Next timed wake in %d s", static_cast<int>(seconds));
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(seconds) * 1000000ULL);
}
#endif
}  // namespace fern::sleeptimer
