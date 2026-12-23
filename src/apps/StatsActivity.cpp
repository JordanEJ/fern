#include "StatsActivity.h"

#include <ArduinoJson.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"
#include "fern/StatusBar.h"
#include "fontIds.h"
#include "sync/ReadingSessionLog.h"
#include "util/TaskWatchdog.h"

namespace {
constexpr const char* LOG_PATH = "/.crosspoint/reading_sessions.jsonl";
constexpr size_t CHUNK = 4096;
constexpr int64_t DAY_SECONDS = 86400;

std::string duration(const uint64_t seconds) {
  const auto minutes = static_cast<unsigned>((seconds + 30) / 60);
  char text[24];
  if (minutes < 60) {
    snprintf(text, sizeof(text), "%um", minutes);
  } else if (minutes < 6000) {
    snprintf(text, sizeof(text), "%uh %02um", minutes / 60, minutes % 60);
  } else {
    snprintf(text, sizeof(text), "%uh", minutes / 60);
  }
  return text;
}

// Calls handle(line) for every complete line of the log.
template <typename Handle>
void forEachLine(HalFile& file, char* buffer, Handle handle) {
  size_t held = 0;
  bool skipping = false;  // inside a line longer than the buffer
  while (true) {
    const int got = file.read(buffer + held, CHUNK - held);
    if (got <= 0) return;
    held += static_cast<size_t>(got);
    resetTaskWatchdogIfSubscribed();
    char* line = buffer;
    char* const end = buffer + held;
    while (auto* newline = static_cast<char*>(memchr(line, '\n', static_cast<size_t>(end - line)))) {
      *newline = '\0';
      if (!skipping) handle(line);
      skipping = false;
      line = newline + 1;
    }
    held = static_cast<size_t>(end - line);
    if (held == CHUNK) {
      held = 0;
      skipping = true;
    }
    memmove(buffer, line, held);
  }
}
}  // namespace

void StatsActivity::load() {
  const auto now = static_cast<time_t>(readingSessionLog::clockNow());
  struct tm local = {};
  localtime_r(&now, &local);
  weekday = (local.tm_wday + 6) % 7;
  struct tm utc = {};
  gmtime_r(&now, &utc);
  utc.tm_isdst = local.tm_isdst;
  const int64_t offset = now - mktime(&utc);
  const int64_t todayIndex = (static_cast<int64_t>(now) + offset) / DAY_SECONDS;

  if (!Storage.exists(LOG_PATH)) return;
  HalFile file = Storage.open(LOG_PATH);
  const auto buffer = makeUniqueNoThrow<char[]>(CHUNK);
  if (!file || !buffer) {
    LOG_ERR("STATS", "Cannot read the reading log");
    return;
  }
  std::map<int64_t, uint32_t> days;  // local day -> seconds
  std::string lastDoc;
  std::map<std::string, uint32_t> books;
  JsonDocument doc;
  forEachLine(file, buffer.get(), [&](char* line) {
    if (deserializeJson(doc, static_cast<const char*>(line))) return;
    const int64_t start = doc["start"] | int64_t{0};
    const uint32_t seconds = doc["secs"] | 0U;
    if (start <= 0 || seconds == 0 || seconds > 7 * DAY_SECONDS) return;
    // The day it was where the reading happened.
    days[(start + (doc["tz"] | 0) * 60) / DAY_SECONDS] += seconds;
    total += seconds;
    lastDoc = doc["doc"] | "";
    lastBook = doc["title"] | "";
    books[lastDoc] += seconds;
  });
  lastBookSeconds = books[lastDoc];
  daysRead = static_cast<int>(days.size());
  for (int i = 0; i <= weekday; ++i) {
    const auto day = days.find(todayIndex - weekday + i);
    if (day != days.end()) week[i] = day->second;
  }
  today = week[weekday];
  // A streak is still alive until a whole day passes without reading.
  int64_t day = days.count(todayIndex) ? todayIndex : todayIndex - 1;
  while (days.count(day--)) ++streak;
}

void StatsActivity::onEnter() {
  Activity::onEnter();
  load();
  requestUpdate();
}

void StatsActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) activityManager.goToApps();
}

void StatsActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight},
                 tr(STR_FERN_STATS));
  if (total == 0) {
    fern::drawTextOnLine(renderer, UI_12_FONT_ID, 276, 340, tr(STR_FERN_NO_READING), true, true);
    fern::drawTextOnLine(renderer, UI_10_FONT_ID, 276, 378, tr(STR_FERN_NO_READING_HINT), true);
    renderer.displayBuffer();
    return;
  }

  uint32_t weekTotal = 0;
  for (const uint32_t seconds : week) weekTotal += seconds;
  fern::drawTextOnLine(renderer, UI_12_FONT_ID, 48, 150, tr(STR_FERN_THIS_WEEK), false, true);
  fern::drawTextOnLine(renderer, NOTOSANS_18_FONT_ID, 48, 192, duration(weekTotal).c_str(), false, true);
  const std::string todayText = std::string(tr(STR_FERN_TODAY)) + "  " + duration(today);
  fern::drawTextOnLine(renderer, UI_10_FONT_ID, 504 - renderer.getTextWidth(UI_10_FONT_ID, todayText.c_str()), 194,
                       todayText.c_str(), false);

  constexpr StrId DAY_NAMES[7] = {StrId::STR_FERN_MON, StrId::STR_FERN_TUE, StrId::STR_FERN_WED, StrId::STR_FERN_THU,
                                  StrId::STR_FERN_FRI, StrId::STR_FERN_SAT, StrId::STR_FERN_SUN};
  constexpr int BASE_Y = 392;
  constexpr int BAR_H = 132;
  const uint32_t top = std::max<uint32_t>(1, *std::max_element(std::begin(week), std::end(week)));
  for (int i = 0; i < 7; ++i) {
    const int cx = 48 + 33 + i * 65;
    if (week[i] > 0) {
      const int h = std::max(4, static_cast<int>(static_cast<uint64_t>(week[i]) * BAR_H / top));
      renderer.fillRectDither(cx - 22, BASE_Y - h, 44, h, i == weekday ? Color::Black : Color::DarkGray);
      const std::string value = std::to_string((week[i] + 30) / 60);
      fern::drawTextOnLine(renderer, SMALL_FONT_ID, cx, BASE_Y - h - 14, value.c_str(), true);
    }
    fern::drawTextOnLine(renderer, SMALL_FONT_ID, cx, BASE_Y + 20, I18N.get(DAY_NAMES[i]), true, i == weekday);
  }
  renderer.drawLine(48, BASE_Y, 504, BASE_Y, true);

  char streakText[24];
  if (streak == 1) {
    snprintf(streakText, sizeof(streakText), "%s", tr(STR_FERN_DAY));
  } else {
    snprintf(streakText, sizeof(streakText), tr(STR_FERN_DAYS), streak);
  }
  const std::pair<const char*, std::string> boxes[3] = {
      {tr(STR_FERN_STREAK), streakText},
      {tr(STR_FERN_DAY_AVERAGE), duration(total / static_cast<uint64_t>(std::max(1, daysRead)))},
      {tr(STR_FERN_ALL_TIME), duration(total)}};
  for (int i = 0; i < 3; ++i) {
    const int x = 40 + 160 * i;
    renderer.drawRoundedRect(x, 448, 152, 86, 2, 14, true);
    fern::drawTextOnLine(renderer, SMALL_FONT_ID, x + 76, 472, boxes[i].first, true);
    fern::drawTextOnLine(renderer, UI_12_FONT_ID, x + 76, 506, boxes[i].second.c_str(), true, true);
  }

  fern::drawTextOnLine(renderer, UI_12_FONT_ID, 48, 578, tr(STR_FERN_LAST_BOOK), false, true);
  const std::string book = renderer.truncatedText(UI_12_FONT_ID, lastBook.c_str(), 456);
  fern::drawTextOnLine(renderer, UI_12_FONT_ID, 48, 614, book.c_str(), false);
  fern::drawTextOnLine(renderer, UI_10_FONT_ID, 48, 646, duration(lastBookSeconds).c_str(), false);
  renderer.displayBuffer();
}
