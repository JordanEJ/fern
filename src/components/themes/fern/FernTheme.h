#pragma once

#include "components/themes/lyra/LyraTheme.h"

// Lyra's drawing with this OS's spacing: a high status bar, a title on its own
// line, tall ruled rows, and no rule under the title.
namespace FernMetrics {
constexpr ThemeMetrics make() {
  ThemeMetrics m = LyraMetrics::values;
  m.headerHeight = 110;
  m.headerUnderlineSize = 0;
  m.headerSidePadding = 42;
  m.listInset = 32;
  m.listRowRadius = 10;
  m.popupCornerRadius = 13;
  m.controlRadius = 12;
  m.sheetRadius = 14;
  m.capsuleRadius = 14;
  return m;
}
constexpr ThemeMetrics values = make();
// Height of a list row on touch boards; the last page keeps it, so page numbers stay put.
constexpr int LIST_ROW_HEIGHT = 72;
}  // namespace FernMetrics
