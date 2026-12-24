#pragma once

class GfxRenderer;

namespace fern {

// Centre line of the status bar on every screen, high on the panel.
inline constexpr int STATUS_Y = 36;
inline constexpr int STATUS_LEFT = 46;
inline constexpr int STATUS_RIGHT = 500;

// Battery pill at the right. Icon only: the number appears by itself below 20%,
// or always when Display > Battery percentage is on. A bolt shows while charging.
// Returns the left edge of what it drew.
int drawBattery(const GfxRenderer& renderer, int right = STATUS_RIGHT, int centerY = STATUS_Y);
// The battery, and left of it the Wi-Fi symbol while the reader is connected.
void drawStatusIcons(const GfxRenderer& renderer, int right = STATUS_RIGHT);
// Clock text centred on x, or starting at x when centered is false. Follows the clock setting.
void drawClock(const GfxRenderer& renderer, int x, bool centered, int centerY = STATUS_Y);
// Clock at the left and the status icons at the right: the bar on every screen but the launcher.
void drawStatusBar(const GfxRenderer& renderer);
// Text whose capitals are centred on centerY. Returns its width.
int drawTextOnLine(const GfxRenderer& renderer, int fontId, int x, int centerY, const char* text, bool centered,
                   bool bold = false, bool black = true);

// The name of the system, large, centred across the screen with its middle at centerY.
void drawNamePlate(const GfxRenderer& renderer, int centerY);
// The same in the middle of the screen, for the boot and lock screens.
void drawNamePlate(const GfxRenderer& renderer);

}  // namespace fern
