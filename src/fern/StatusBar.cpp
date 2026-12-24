#include "StatusBar.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>

#include "CrossPointSettings.h"
#include "components/icons/listIcons.h"
#include "fern/Bluetooth.h"
#include "fern/NamePlateArt.h"
#include "fontIds.h"

namespace fern {
namespace {
constexpr int PILL_W = 38;
constexpr int PILL_H = 18;
}  // namespace

int drawTextOnLine(const GfxRenderer& renderer, const int fontId, int x, const int centerY, const char* text,
                   const bool centered, const bool bold, const bool black) {
  const auto style = bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  const int width = renderer.getTextWidth(fontId, text, style);
  if (centered) x -= width / 2;
  int y = centerY - renderer.getLineHeight(fontId) / 2;
  const auto font = renderer.getFontMap().find(fontId);
  if (font != renderer.getFontMap().end()) {
    if (const auto cap = font->second.getGlyph('H', style)) {
      y = centerY - renderer.getFontAscenderSize(fontId) + static_cast<int>(cap->top) -
          static_cast<int>(cap->height) / 2;
    }
  }
  renderer.drawText(fontId, x, y, text, black, style);
  return width;
}

int drawBattery(const GfxRenderer& renderer, const int right, const bool showPercent) {
  constexpr int centerY = STATUS_Y;
  const int percent = std::min<int>(powerManager.getBatteryPercentage(), 100);
  const bool charging = gpio.isUsbConnected();
  const int x = right - PILL_W;
  const int y = centerY - PILL_H / 2;
  renderer.drawRoundedRect(x, y, PILL_W, PILL_H, 2, PILL_H / 2, true);
  constexpr int INSET = 4;
  constexpr int FULL = PILL_W - 2 * INSET;
  constexpr int FILL_H = PILL_H - 2 * INSET;
  if (percent > 0) {
    const int w = std::max(FILL_H, FULL * percent / 100);
    renderer.fillRoundedRect(x + INSET, y + INSET, w, FILL_H, FILL_H / 2, Color::Black);
  }
  int left = x;
  if (charging) {
    // Bolt beside the pill, 14 wide by 20 high.
    static constexpr uint16_t BOLT[20] = {0x0060, 0x00E0, 0x01E0, 0x03C0, 0x07C0, 0x0F80, 0x0F80, 0x1F00, 0x3FFC, 0x3FF8,
                                          0x3FF0, 0x03E0, 0x03C0, 0x07C0, 0x0780, 0x0700, 0x0E00, 0x0C00, 0x1800, 0x1000};
    left -= 20;
    for (int row = 0; row < 20; ++row) {
      for (int col = 0; col < 14; ++col) {
        if ((BOLT[row] >> (13 - col)) & 1) renderer.drawPixel(left + col, centerY - 10 + row, true);
      }
    }
  }
  if (showPercent || percent < LOW_BATTERY || SETTINGS.hideBatteryPercentage != CrossPointSettings::HIDE_ALWAYS) {
    char text[8];
    snprintf(text, sizeof(text), "%d%%", percent);
    left -= 8 + renderer.getTextWidth(UI_10_FONT_ID, text);
    drawTextOnLine(renderer, UI_10_FONT_ID, left, centerY, text, false);
  }
  return left;
}

// Draws a 24 px symbol that ends `right` of it, on the status line. Clear bits are ink.
static int drawSymbol(const GfxRenderer& renderer, const int right, const uint8_t* bits) {
  constexpr int SIZE = 24;
  const int x = right - SIZE;
  const int y = STATUS_Y - SIZE / 2;
  for (int row = 0; row < SIZE; ++row) {
    for (int col = 0; col < SIZE; ++col) {
      if (!((bits[row * (SIZE / 8) + col / 8] >> (7 - col % 8)) & 1)) renderer.drawPixel(x + col, y + row, true);
    }
  }
  return x;
}

void drawStatusIcons(const GfxRenderer& renderer, const int right, const bool showPercent) {
  int left = drawBattery(renderer, right, showPercent) - 6;
  if (WiFi.status() == WL_CONNECTED) left = drawSymbol(renderer, left, icon_wifi_24_bits) - 2;
  if (bluetooth::connected()) drawSymbol(renderer, left, icon_bluetooth_24_bits);
}

void drawClock(const GfxRenderer& renderer, const int x, const bool centered, const int centerY) {
  char text[10];
  if (!SETTINGS.clockShowInHeader || !halClock.isAvailable() ||
      !halClock.formatTime(text, sizeof(text), SETTINGS.clockFormat == 1)) {
    return;
  }
  drawTextOnLine(renderer, UI_10_FONT_ID, x, centerY, text, centered);
}

void drawStatusBar(const GfxRenderer& renderer, const bool showPercent) {
  drawClock(renderer, STATUS_LEFT, false);
  drawStatusIcons(renderer, renderer.getScreenWidth() - (552 - STATUS_RIGHT), showPercent);
}

void drawArt(const GfxRenderer& renderer, const uint8_t* bits, const int width, const int height, const int left,
             const int top) {
  const int rowBytes = (width + 7) / 8;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      if ((bits[y * rowBytes + (x >> 3)] >> (7 - (x & 7))) & 1) renderer.drawPixel(left + x, top + y);
    }
  }
}

void drawNamePlate(const GfxRenderer& renderer) {
  drawArt(renderer, art::WORDMARK_LARGE, art::WORDMARK_LARGE_W, art::WORDMARK_LARGE_H,
          (renderer.getScreenWidth() - art::WORDMARK_LARGE_W) / 2,
          (renderer.getScreenHeight() - art::WORDMARK_LARGE_H) / 2);
}

}  // namespace fern
