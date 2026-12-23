#include "BluetoothActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include "components/UITheme.h"
#include "fontIds.h"

namespace fui = freeink::ui;

const char* BluetoothActivity::headerTitle() const { return tr(STR_BT_PAGE_TURNER); }

void BluetoothActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  // There is no Bluetooth driver to switch yet: the switch shows the truth, off.
  row.label = tr(STR_BT_PAGE_TURNER);
  row.actionValue = 0;
  GUI.setCheckboxRow(row, false);
  fui::ListProps props;
  props.items = &row;
  props.count = 1;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void BluetoothActivity::drawFooter() {
  constexpr int SIDE = 48;
  constexpr int TOP = 230;
  constexpr int MAX_LINES = 3;
  UITheme::drawCenteredWrappedText(renderer, Rect{SIDE, TOP, renderer.getScreenWidth() - 2 * SIDE, 110}, UI_10_FONT_ID,
                                   tr(STR_FERN_BT_LATER), MAX_LINES);
  UiListActivity::drawFooter();
}
