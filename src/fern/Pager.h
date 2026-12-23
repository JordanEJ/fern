#pragma once

#include "components/themes/BaseTheme.h"  // Rect

class GfxRenderer;

namespace fern {

// "n / m" between two arrow buttons near the bottom of a page, for screens that draw themselves.
void drawPager(const GfxRenderer& renderer, int page, int pages);
// Touch area of the arrow that goes back (-1) or forward (+1).
Rect pagerArrow(int step);
// The step a tap at x, y asks for, or 0. Arrows with no page behind them do nothing.
int pagerStep(int page, int pages, int x, int y);
void drawChevron(const GfxRenderer& renderer, int x, int y, int direction);

}  // namespace fern
