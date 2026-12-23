#pragma once

#include <atomic>
#include <vector>

#include "components/UiAppHost.h"

class GfxRenderer;

// Turns a fui::ListNav list into whole pages: no partial rows, no scroll bar,
// and "n / m" with arrow buttons under any list that does not fit.
// turn() may be called from the input task; everything else runs on the render task.
class ListPager {
 public:
  void reset();
  void turn(int delta) { pending.fetch_add(delta); }
  // Fills in the list style, reserves the pager band when needed, and picks the page. Call in place of
  // screen.syncListViewport(), right before screen.list(props). pageAction is sent with -1 or +1.
  void sync(UiAppHost::UiScreen& screen, freeink::ui::ListNav& nav, freeink::ui::ListProps& props, int count,
            freeink::ui::ActionId pageAction, bool showSelection, int selectionOffset = 0);
  // After a build: true when it must run again, because wrapped rows left some out or the page did not
  // hold the selection yet.
  bool consumeRebuild(freeink::ui::ListNav& nav);
  void draw(const GfxRenderer& renderer) const;

 private:
  std::atomic<int> pending{0};
  const freeink::ui::ListNav* nav = nullptr;
  int count = -1;
  int pageRows = 0;             // rows on a full page, as last drawn
  std::vector<int> pageStarts;  // first row of every page before the current one
  bool shown = false;
  freeink::ui::Rect band{};
};
