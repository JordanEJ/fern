#include "SleepScreens.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "assets/sleep_leaf.h"
#include "fern/QuoteLayouts.h"
#include "fern/SleepTimer.h"
#include "fern/StatusBar.h"
#include "fontIds.h"

namespace fern {
namespace {

// One pen stroke piece: a cubic curve. Digits sit in a box about 100 wide and 157 tall.
struct Curve {
  int8_t digit;
  uint8_t x0, y0, x1, y1, x2, y2, x3, y3;
};

constexpr Curve CURVES[] = {
    {0, 52, 0, 78, 0, 91, 30, 91, 62},        {0, 91, 62, 91, 105, 72, 157, 38, 157},
    {0, 38, 157, 12, 157, 0, 128, 0, 97},     {0, 0, 97, 0, 50, 18, 0, 52, 0},
    {1, 16, 38, 32, 30, 46, 17, 55, 0},       {1, 55, 0, 55, 50, 55, 100, 52, 156},
    {1, 6, 156, 36, 158, 66, 154, 98, 154},   {2, 3, 32, 0, 14, 20, 1, 48, 1},
    {2, 48, 1, 72, 1, 88, 13, 91, 26},        {2, 91, 26, 96, 60, 64, 73, 39, 97},
    {2, 39, 97, 20, 117, 6, 134, 2, 156},     {2, 2, 156, 33, 152, 66, 151, 98, 149},
    {3, 6, 20, 13, 7, 28, 0, 46, 0},          {3, 46, 0, 70, 0, 86, 14, 86, 36},
    {3, 86, 36, 86, 58, 66, 71, 38, 72},      {3, 38, 72, 72, 72, 94, 89, 94, 115},
    {3, 94, 115, 94, 141, 72, 157, 44, 157},  {3, 44, 157, 24, 157, 8, 148, 0, 132},
    {4, 62, 0, 46, 40, 26, 78, 0, 108},       {4, 0, 108, 32, 108, 64, 107, 98, 105},
    {4, 70, 58, 70, 90, 69, 124, 68, 157},    {5, 86, 2, 62, 3, 38, 3, 16, 4},
    {5, 16, 4, 14, 24, 11, 46, 8, 70},        {5, 8, 70, 20, 60, 34, 56, 48, 56},
    {5, 48, 56, 76, 56, 93, 78, 93, 104},     {5, 93, 104, 93, 136, 72, 157, 42, 157},
    {5, 42, 157, 24, 157, 9, 149, 0, 136},    {6, 93, 5, 87, 1, 82, 0, 76, 0},
    {6, 76, 0, 46, 0, 0, 42, 0, 103},         {6, 0, 103, 0, 138, 16, 157, 39, 157},
    {6, 39, 157, 70, 157, 89, 140, 89, 117},  {6, 89, 117, 89, 94, 66, 79, 42, 79},
    {6, 42, 79, 20, 79, 5, 96, 6, 122},       {7, 3, 3, 34, 3, 64, 2, 95, 0},
    {7, 95, 0, 72, 46, 46, 100, 30, 157},     {8, 82, 28, 78, 10, 64, 0, 46, 0},
    {8, 46, 0, 24, 0, 9, 14, 9, 36},          {8, 9, 36, 9, 62, 38, 68, 58, 80},
    {8, 58, 80, 80, 92, 92, 102, 92, 121},    {8, 92, 121, 92, 143, 72, 157, 46, 157},
    {8, 46, 157, 20, 157, 2, 143, 2, 121},    {8, 2, 121, 2, 98, 26, 88, 46, 76},
    {8, 46, 76, 68, 64, 86, 54, 82, 28},      {9, 91, 42, 90, 64, 72, 80, 46, 80},
    {9, 46, 80, 20, 80, 3, 62, 3, 40},        {9, 3, 40, 3, 16, 22, 0, 48, 0},
    {9, 48, 0, 76, 0, 91, 16, 91, 42},        {9, 91, 42, 92, 90, 78, 130, 44, 157},
};

constexpr float SCALE = 1.5f;
constexpr int PEN = 5;  // Radius
constexpr int DIGIT_GAP = 34;
constexpr int TOP_Y = 124;
constexpr int BOTTOM_Y = 409;

void drawDigit(const GfxRenderer& renderer, const int digit, const int left, const int top) {
  for (const Curve& c : CURVES) {
    if (c.digit != digit) continue;
    constexpr int STEPS = 160;
    for (int i = 0; i <= STEPS; ++i) {
      const float t = static_cast<float>(i) / STEPS;
      const float u = 1 - t;
      const float a = u * u * u, b = 3 * u * u * t, d = 3 * u * t * t, e = t * t * t;
      const float x = static_cast<float>(left) + SCALE * (a * c.x0 + b * c.x1 + d * c.x2 + e * c.x3);
      const float y = static_cast<float>(top) + SCALE * (a * c.y0 + b * c.y1 + d * c.y2 + e * c.y3);
      const int cx = static_cast<int>(std::lround(x));
      const int cy = static_cast<int>(std::lround(y));
      for (int dy = -PEN; dy <= PEN; ++dy) {
        for (int dx = -PEN; dx <= PEN; ++dx) {
          if (dx * dx + dy * dy <= PEN * PEN + PEN) renderer.drawPixel(cx + dx, cy + dy);
        }
      }
    }
  }
}

// Left and right edge of a digit's ink, in the units of CURVES.
void inkOf(const int digit, float& from, float& to) {
  from = 100;
  to = 0;
  for (const Curve& c : CURVES) {
    if (c.digit != digit) continue;
    for (int i = 0; i <= 20; ++i) {
      const float t = static_cast<float>(i) / 20;
      const float u = 1 - t;
      const float x = u * u * u * c.x0 + 3 * u * u * t * c.x1 + 3 * u * t * t * c.x2 + t * t * t * c.x3;
      from = std::min(from, x);
      to = std::max(to, x);
    }
  }
}

// Two digits as a pair in the middle of the screen, by what is drawn: their widths differ.
void drawPair(const GfxRenderer& renderer, const int number, const int top) {
  float from[2];
  float to[2];
  inkOf(number / 10, from[0], to[0]);
  inkOf(number % 10, from[1], to[1]);
  const int first = static_cast<int>(std::lround(SCALE * (to[0] - from[0]))) + 2 * PEN;
  const int second = static_cast<int>(std::lround(SCALE * (to[1] - from[1]))) + 2 * PEN;
  const int left = (renderer.getScreenWidth() - first - DIGIT_GAP - second) / 2 + PEN;
  drawDigit(renderer, number / 10, left - static_cast<int>(std::lround(SCALE * from[0])), top);
  drawDigit(renderer, number % 10, left + first + DIGIT_GAP - static_cast<int>(std::lround(SCALE * from[1])), top);
}

// One line of the file at a time, in fixed memory. False at the end of the file.
constexpr size_t MAX_LINE = 400;
bool readLine(HalFile& file, char* out, bool& tooLong) {
  size_t length = 0;
  tooLong = false;
  bool any = false;
  char c = 0;
  while (file.read(&c, 1) == 1) {
    any = true;
    if (c == '\n') break;
    if (c == '\r') continue;
    if (length + 1 < MAX_LINE) {
      out[length++] = c;
    } else {
      tooLong = true;
    }
  }
  out[length] = '\0';
  return any;
}

std::string trimmed(const std::string& text) {
  const size_t from = text.find_first_not_of(" \t\"");
  if (from == std::string::npos) return "";
  return text.substr(from, text.find_last_not_of(" \t\"") - from + 1);
}

}  // namespace

bool drawSleepClock(GfxRenderer& renderer, const bool withLeaf) {
  tm now{};
  if (!halClock.isAvailable() || !halClock.localTime(now) || now.tm_year < 124) return false;
  sleeptimer::drew(now);
#if defined(SIMULATOR)
  if (const char* pretend = getenv("FERN_CLOCK")) sscanf(pretend, "%d:%d", &now.tm_hour, &now.tm_min);
#endif
  int hour = now.tm_hour;
  if (SETTINGS.clockFormat == 1) hour = hour % 12 == 0 ? 12 : hour % 12;
  renderer.clearScreen();
  if (withLeaf) {
    if (const auto leaf = unpack(art::SLEEP_LEAF)) renderer.writeFramebufferRegion(0, 0, 552, 768, leaf.get());
  }
  drawPair(renderer, hour, TOP_Y);
  drawPair(renderer, now.tm_min, BOTTOM_Y);
  return true;
}

bool drawSleepYear(GfxRenderer& renderer) {
  tm now{};
  if (!halClock.isAvailable() || !halClock.localTime(now) || now.tm_year < 124) return false;
  sleeptimer::drew(now);
  const int year = now.tm_year + 1900;
  const int days = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0 ? 366 : 365;
  constexpr int COLUMNS = 16;
  constexpr int PITCH = 28;
  constexpr int RADIUS = 8;
  const int left = (renderer.getScreenWidth() - (COLUMNS - 1) * PITCH) / 2;
  const int top = (renderer.getScreenHeight() - (days - 1) / COLUMNS * PITCH) / 2;
  renderer.clearScreen();
  for (int day = 0; day < days; ++day) {
    const int cx = left + day % COLUMNS * PITCH;
    const int cy = top + day / COLUMNS * PITCH;
    for (int dy = -RADIUS; dy <= RADIUS; ++dy) {
      for (int dx = -RADIUS; dx <= RADIUS; ++dx) {
        const int distance = dx * dx + dy * dy;
        if (distance > RADIUS * RADIUS + RADIUS / 2) continue;
        // Past days are solid, days to come pale, and today is a ring around a dot.
        const bool ink = day < now.tm_yday   ? true
                         : day > now.tm_yday ? ((cx + dx) & 1) == 0 && ((cy + dy) & 1) == 0
                                             : distance > (RADIUS - 2) * (RADIUS - 2) || distance <= 12;
        if (ink) renderer.drawPixel(cx + dx, cy + dy);
      }
    }
  }
  return true;
}

bool drawSleepQuote(GfxRenderer& renderer) {
  HalFile file;
  if (!Storage.exists("/quotes.txt") || !Storage.openFileForRead("SLP", "/quotes.txt", file)) return false;
  char line[MAX_LINE];
  std::string chosen;
  uint32_t seen = 0;
  bool tooLong = false;
  bool first = true;
  while (readLine(file, line, tooLong)) {
    const char* start = line;
    if (first && static_cast<uint8_t>(line[0]) == 0xEF && static_cast<uint8_t>(line[1]) == 0xBB) start += 3;  // BOM
    first = false;
    if (tooLong) {
      LOG_ERR("SLP", "quotes.txt: a line over %u bytes was skipped", static_cast<unsigned>(MAX_LINE - 1));
      continue;
    }
    if (*start == '#' || trimmed(start).empty()) continue;
    // Every line so far has the same chance of being the one kept.
    if (random(static_cast<long>(++seen)) == 0) chosen = start;
  }
  if (chosen.empty()) return false;

  const size_t bar = chosen.rfind('|');
  const std::string quote = trimmed(chosen.substr(0, bar));
  const std::string author = bar == std::string::npos ? "" : trimmed(chosen.substr(bar + 1));
  if (quote.empty()) return false;

  int layout = static_cast<int>(random(QUOTE_LAYOUTS));
#if defined(SIMULATOR)
  if (const char* wanted = getenv("FERN_QUOTE_LAYOUT")) layout = atoi(wanted);
#endif
  if (drawQuoteLayout(renderer, layout, quote, author)) return true;

  // Very long, or in letters the large type does not have: the reading fonts, plainly.
  renderer.clearScreen();
  constexpr int WIDTH = 420;
  constexpr int MAX_HEIGHT = 560;
  // The largest size that fits; the last one is cut with "..." if even that does not.
  constexpr int FONTS[] = {NOTOSANS_18_FONT_ID, NOTOSANS_16_FONT_ID, NOTOSANS_14_FONT_ID, UI_10_FONT_ID};
  int font = FONTS[0];
  int step = 0;
  std::vector<std::string> lines;
  for (const int candidate : FONTS) {
    font = candidate;
    step = renderer.getLineHeight(font) * 6 / 5;
    const int limit = MAX_HEIGHT / step;
    lines = renderer.wrappedText(font, quote.c_str(), WIDTH, candidate == FONTS[std::size(FONTS) - 1] ? limit : limit + 1);
    if (static_cast<int>(lines.size()) <= limit) break;
  }
  const int authorSpace = author.empty() ? 0 : 60;
  int y = (renderer.getScreenHeight() - static_cast<int>(lines.size()) * step - authorSpace) / 2;
  for (const std::string& text : lines) {
    renderer.drawCenteredText(font, y, text.c_str());
    y += step;
  }
  if (!author.empty()) {
    const int middle = renderer.getScreenWidth() / 2;
    renderer.fillRect(middle - 18, y + 16, 36, 2);
    renderer.drawCenteredText(UI_10_FONT_ID, y + 34, author.c_str());
  }
  return true;
}

void drawPoweredOff(GfxRenderer& renderer) {
  renderer.clearScreen();
  drawNamePlate(renderer);
  renderer.drawCenteredText(SMALL_FONT_ID, renderer.getScreenHeight() / 2 + 95, tr(STR_FERN_POWERED_OFF));
}

}  // namespace fern
