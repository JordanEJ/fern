#include "ListPager.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <cstdio>

#include "fern/StatusBar.h"
#include "fontIds.h"

namespace fui = freeink::ui;

namespace {
constexpr int16_t PAGER_BAND = 68;
}  // namespace

void ListPager::reset() {
  nav = nullptr;
  pending.store(0);
}

void ListPager::sync(UiAppHost::UiScreen& screen, fui::ListNav& n, fui::ListProps& props, const int rows_,
                     const fui::ActionId pageAction, const bool showSelection, const int selectionOffset) {
  props.toggleCheckbox = false;
  props.toggleWidth = 56;
  props.toggleHeight = 30;
  props.toggleRadius = 15;
  props.toggleKnobRadius = 9;
  props.toggleKnobInset = 6;
  props.toggleBorderWidth = 3;
  props.partialTrailingRow = false;
  props.scrollIndicator = false;
  props = screen.resolveListProps(props);

  if (nav != &n || count != rows_) {
    nav = &n;
    count = rows_;
    pageRows = 0;
    pageStarts.clear();
    shown = false;
  }
  // Once shown, the pager stays until the list changes: rows can wrap, so the estimate alone may say
  // everything fits when the drawn page showed otherwise (see render()).
  if (fui::listVisibleRows(screen.body(), props.rowHeight, props.rowGap) < count) shown = true;
  if (shown) {
    band = screen.takeBottom(PAGER_BAND);
    // Generous targets: the whole band, left half and right half.
    const auto half = static_cast<int16_t>(band.width / 2);
    screen.frame().hit(fui::Rect{band.x, band.y, half, band.height}, pageAction, -1, fui::InputTouch);
    screen.frame().hit(fui::Rect{static_cast<int16_t>(band.x + half), band.y, half, band.height},
                       pageAction, 1, fui::InputTouch);
  }

  const bool following = n.followOnBuild.load();
  int top = std::clamp(n.top, 0, std::max(0, count - 1));
  if (n.trusts(count) && top + n.drawnRows < count) pageRows = n.drawnRows;  // a full page was measured
  const int drawn = n.trusts(count) ? n.drawnRows : 0;
  screen.syncListViewport(n, props, count, selectionOffset);
  const int rows = std::max(1, pageRows > 0 ? pageRows : n.visibleRows);

  const int selected = props.selectedIndex;
  const int pages = pending.exchange(0);
  if (following && selected >= 0 && (drawn == 0 || selected < top || selected >= top + drawn)) {
    // Open on the page that holds the selection.
    pageStarts.clear();
    for (top = 0; top + rows <= selected; top += rows) pageStarts.push_back(top);
  } else if (pages > 0 && top + rows < count) {
    pageStarts.push_back(top);
    top += drawn > 0 ? drawn : rows;
  } else if (pages < 0 && top > 0) {
    if (pageStarts.empty()) {
      top = std::max(0, top - rows);
    } else {
      top = pageStarts.back();
      pageStarts.pop_back();
    }
  }
  if (top == 0) pageStarts.clear();
  n.top = top;
  props.topIndex = static_cast<uint16_t>(top);
  if (!showSelection) {
    // Style the selection away but still report it: the nav needs to see it drawn to stop following it.
    props.rowStyles.selected = props.rowStyles.normal;
    props.selectionMarker = fui::SelectionMarker::None;
  }
}

bool ListPager::consumeRebuild(fui::ListNav& n) {
  const bool follow = n.consumeRebuildNeeded();
  if (shown || nav != &n || n.top + n.drawnRows >= count) return follow;
  shown = true;
  return true;
}

void ListPager::draw(const GfxRenderer& renderer) const {
  if (!shown || !nav) return;
  const int rows = std::max(1, pageRows > 0 ? pageRows : nav->drawnRows);
  const int page = static_cast<int>(pageStarts.size()) + 1;
  const int left = std::max(0, count - nav->top - nav->drawnRows);
  const int total = page + (left + rows - 1) / rows;
  const int cx = band.x + band.width / 2;
  const int cy = band.y + PAGER_BAND / 2 - 4;
  constexpr int BUTTON_W = 60;
  constexpr int BUTTON_H = 40;
  constexpr int OFFSET = 80;
  for (const int side : {-1, 1}) {
    if (side < 0 ? page <= 1 : page >= total) continue;
    const int x = cx + side * OFFSET;
    renderer.drawRoundedRect(x - BUTTON_W / 2, cy - BUTTON_H / 2, BUTTON_W, BUTTON_H, 2, 12, true);
    for (int i = -1; i <= 1; ++i) {
      renderer.drawLine(x - side * 4 + i, cy - 9, x + side * 5 + i, cy);
      renderer.drawLine(x + side * 5 + i, cy, x - side * 4 + i, cy + 9);
    }
  }
  char text[16];
  snprintf(text, sizeof(text), "%d / %d", page, total);
  fern::drawTextOnLine(renderer, UI_10_FONT_ID, cx, cy, text, true);
}
