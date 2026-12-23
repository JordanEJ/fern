#include "HalClock.h"

#include <BoardConfig.h>
#include <Logging.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <time.h>

#if FREEINK_DEVICE_EEGO_A4 && !defined(SIMULATOR)
#include <I2cBusLock.h>
#include <Wire.h>
#endif

HalClock halClock;  // Singleton instance

void HalClock::begin() {
  _available = _sdkRtc.begin();
  LOG_INF("CLK", _available ? "SDK RTC found" : "RTC not found");
  if (_available) startIfStopped();
}

void HalClock::startIfStopped() {
#if FREEINK_DEVICE_EEGO_A4 && !defined(SIMULATOR)
  // The stock firmware clears the time by setting the PCF8563's STOP bit. Setting the time does not
  // clear that bit, so the clock would show the right time once and then stand still.
  constexpr uint8_t CONTROL_1 = 0x00;
  constexpr uint8_t SECONDS = 0x02;
  constexpr uint8_t STOP_OR_TEST = 0x20 | 0x80;
  constexpr uint8_t TIME_NOT_VALID = 0x80;
  const freeink::I2cBusLock busLock;
  const uint8_t addr = BoardConfig::ACTIVE.sensors.rtcAddr;
  auto& wire = BoardConfig::ACTIVE.sensors.i2cBus == 1 ? Wire1 : Wire;
  wire.beginTransmission(addr);
  wire.write(CONTROL_1);
  if (wire.endTransmission(false) != 0 || wire.requestFrom(addr, static_cast<uint8_t>(1)) < 1) return;
  const uint8_t control = wire.read();
  if ((control & STOP_OR_TEST) == 0) return;
  const auto write = [&wire, addr](const uint8_t reg, const uint8_t value) {
    wire.beginTransmission(addr);
    wire.write(reg);
    wire.write(value);
    return wire.endTransmission() == 0;
  };
  _wasStopped = write(SECONDS, TIME_NOT_VALID) && write(CONTROL_1, 0);
  LOG_INF("CLK", "RTC was stopped (control 0x%02x), %s", control, _wasStopped ? "started" : "could not start it");
#endif
}

namespace {
// UTC calendar date -> Unix epoch, no timezone involvement (newlib has no
// timegm). Days-from-civil per Howard Hinnant's algorithm.
time_t epochFromUtc(const Rtc::DateTime& dt) {
  int y = dt.year;
  const int m = dt.month;
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153u * static_cast<unsigned>(m + (m > 2 ? -3 : 9)) + 2u) / 5u + dt.day - 1u;
  const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
  const long days = static_cast<long>(era) * 146097L + static_cast<long>(doe) - 719468L;
  return static_cast<time_t>(days) * 86400 + dt.hour * 3600L + dt.minute * 60L + dt.second;
}
}  // namespace

void HalClock::setTimezone(const char* posixTz) {
  setenv("TZ", posixTz && posixTz[0] != '\0' ? posixTz : "UTC0", 1);
  tzset();
  _lastPollMs = 0;  // re-derive local time under the new rule immediately
}

bool HalClock::cachedUtc(time_t& out) const {
  if (!_available) return false;

  const unsigned long now = millis();
  if (_lastPollMs == 0 || (now - _lastPollMs) >= CLOCK_POLL_MS) {
    Rtc::DateTime dt;
    if (_sdkRtc.now(dt)) {
      _cachedUtc = epochFromUtc(dt);
      _hasCachedTime = true;
      _lastReadMs = now;
    } else if (!_hasCachedTime) {
      return false;
    }
    _lastPollMs = now != 0 ? now : 1;  // 0 doubles as the invalidation sentinel
  }
  out = _cachedUtc;
  return true;
}

bool HalClock::utcNow(time_t& out) const {
  time_t cached;
  if (!cachedUtc(cached)) return false;
  const unsigned long age = millis() - _lastReadMs;
  if (age >= 3 * CLOCK_POLL_MS) return false;
  out = cached + static_cast<time_t>(age / 1000);
  return true;
}

bool HalClock::localTime(struct tm& out) const {
  time_t utc;
  if (!cachedUtc(utc)) return false;
  localtime_r(&utc, &out);
  return true;
}

bool HalClock::formatTime(char* buf, size_t bufSize, bool use12Hour) const {
  if (bufSize < (use12Hour ? 9u : 6u)) return false;
  struct tm local;
  if (!localTime(local)) return false;

  if (use12Hour) {
    const bool pm = local.tm_hour >= 12;
    int hour12 = local.tm_hour % 12;
    if (hour12 == 0) hour12 = 12;
    snprintf(buf, bufSize, "%d:%02d %s", hour12, local.tm_min, pm ? "PM" : "AM");
  } else {
    snprintf(buf, bufSize, "%02d:%02d", local.tm_hour, local.tm_min);
  }
  return true;
}

bool HalClock::setUtc(const time_t utc) {
  if (!_available) return false;
  struct tm t;
  gmtime_r(&utc, &t);
  const Rtc::DateTime dt{static_cast<uint16_t>(t.tm_year + 1900), static_cast<uint8_t>(t.tm_mon + 1),
                         static_cast<uint8_t>(t.tm_mday),         static_cast<uint8_t>(t.tm_hour),
                         static_cast<uint8_t>(t.tm_min),          static_cast<uint8_t>(t.tm_sec),
                         static_cast<uint8_t>(t.tm_wday)};
  if (!_sdkRtc.set(dt)) return false;
  _cachedUtc = utc;
  _hasCachedTime = true;
  _lastReadMs = millis();
  _lastPollMs = 0;
  return true;
}

bool HalClock::syncFromNTP() {
  if (!_available) return false;

  if (WiFi.status() != WL_CONNECTED) {
    LOG_ERR("CLK", "WiFi not connected, cannot sync NTP");
    return false;
  }

  LOG_INF("CLK", "Starting NTP sync...");
  // configTzTime overwrites the process TZ with UTC0 for the SNTP exchange;
  // remember the display timezone so it can be restored below.
  const char* tzBefore = getenv("TZ");
  char savedTz[64] = {0};
  if (tzBefore) snprintf(savedTz, sizeof(savedTz), "%s", tzBefore);
  configTzTime("UTC0", "pool.ntp.org", "time.nist.gov");

  // Wait for SNTP sync to complete (up to 5 seconds)
  constexpr int maxAttempts = 50;
  for (int i = 0; i < maxAttempts; i++) {
    if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
      time_t now = time(nullptr);
      struct tm timeinfo;
      gmtime_r(&now, &timeinfo);

      Rtc::DateTime dt;
      dt.year = static_cast<uint16_t>(timeinfo.tm_year + 1900);
      dt.month = static_cast<uint8_t>(timeinfo.tm_mon + 1);
      dt.day = static_cast<uint8_t>(timeinfo.tm_mday);
      dt.hour = static_cast<uint8_t>(timeinfo.tm_hour);
      dt.minute = static_cast<uint8_t>(timeinfo.tm_min);
      dt.second = static_cast<uint8_t>(timeinfo.tm_sec);
      dt.weekday = static_cast<uint8_t>(timeinfo.tm_wday);
      const bool ok = _sdkRtc.set(dt);
      if (ok) {
        _cachedUtc = epochFromUtc(dt);
        _hasCachedTime = true;
        _lastReadMs = millis();  // the chip now holds this reading
        _lastPollMs = 0;
        LOG_INF("CLK", "RTC set to %04u-%02u-%02u %02u:%02u:%02u UTC", dt.year, dt.month, dt.day, dt.hour, dt.minute,
                dt.second);
      }
      setTimezone(savedTz);
      return ok;
    }
    delay(100);
  }

  LOG_ERR("CLK", "NTP sync timed out");
  setTimezone(savedTz);
  return false;
}
