#pragma once

#include <cstdint>

class GfxRenderer;

namespace fern {

// Centre line of the status bar on every screen, high on the panel.
inline constexpr int STATUS_Y = 36;
inline constexpr int STATUS_LEFT = 46;
inline constexpr int STATUS_RIGHT = 500;

// Below this the battery percentage shows even with its switch off.
inline constexpr int LOW_BATTERY = 20;

// Battery pill at the right, with a bolt while charging. The number shows when Display >
// Battery percentage is on, on a low battery, or when showPercent asks for it. Returns the left edge of what it drew.
int drawBattery(const GfxRenderer& renderer, int right = STATUS_RIGHT, bool showPercent = false);
// The battery, and left of it the Wi-Fi symbol while the reader is connected.
void drawStatusIcons(const GfxRenderer& renderer, int right = STATUS_RIGHT, bool showPercent = false);
// Clock text centred on x, or starting at x when centered is false. Follows the clock setting.
void drawClock(const GfxRenderer& renderer, int x, bool centered, int centerY = STATUS_Y);
// Clock at the left and the status icons at the right: the bar on every screen but the launcher.
void drawStatusBar(const GfxRenderer& renderer, bool showPercent = false);
// Text whose capitals are centred on centerY. Returns its width.
int drawTextOnLine(const GfxRenderer& renderer, int fontId, int x, int centerY, const char* text, bool centered,
                   bool bold = false, bool black = true);

// Black artwork: row-major, MSB first, 1 = ink.
void drawArt(const GfxRenderer& renderer, const uint8_t* bits, int width, int height, int left, int top);
// The name of the system, large, centred on the screen. For the boot and lock screens.
void drawNamePlate(const GfxRenderer& renderer);

}  // namespace fern
