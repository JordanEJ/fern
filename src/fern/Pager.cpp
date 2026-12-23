#include "Pager.h"

#include <GfxRenderer.h>

#include <cstdio>

#include "StatusBar.h"
#include "fontIds.h"

namespace fern {
namespace {
constexpr int CENTER_X = 276;
constexpr int CENTER_Y = 714;
constexpr int ARROW_X = 80;  // from the centre
}  // namespace

void drawChevron(const GfxRenderer& renderer, const int x, const int y, const int direction) {
  for (int i = -1; i <= 1; ++i) {
    renderer.drawLine(x - direction * 4 + i, y - 9, x + direction * 5 + i, y);
    renderer.drawLine(x + direction * 5 + i, y, x - direction * 4 + i, y + 9);
  }
}

Rect pagerArrow(const int step) { return Rect{CENTER_X + step * ARROW_X - 50, CENTER_Y - 32, 100, 64}; }

int pagerStep(const int page, const int pages, const int x, const int y) {
  for (const int step : {-1, 1}) {
    if (page + step < 1 || page + step > pages) continue;
    const Rect area = pagerArrow(step);
    if (x >= area.x && x < area.x + area.width && y >= area.y && y < area.y + area.height) return step;
  }
  return 0;
}

void drawPager(const GfxRenderer& renderer, const int page, const int pages) {
  char text[24];
  snprintf(text, sizeof(text), "%d / %d", page, pages);
  drawTextOnLine(renderer, UI_10_FONT_ID, CENTER_X, CENTER_Y, text, true);
  for (const int step : {-1, 1}) {
    if (page + step < 1 || page + step > pages) continue;
    const int x = CENTER_X + step * ARROW_X;
    renderer.drawRoundedRect(x - 30, CENTER_Y - 20, 60, 40, 2, 12, true);
    drawChevron(renderer, x, CENTER_Y, step);
  }
}

}  // namespace fern
