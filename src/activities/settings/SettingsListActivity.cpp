#include "SettingsListActivity.h"

#include <GfxRenderer.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>

#include "BluetoothActivity.h"
#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "SettingsActivity.h"
#include "activities/network/WifiSelectionActivity.h"
#include "apps/InstalledAppsActivity.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"

namespace fui = freeink::ui;

namespace {
constexpr int16_t ICON_SIZE = 32;
// Row icons, indexed by SettingsSection.
constexpr const freeink::Icon* SECTION_ICONS[SETTINGS_SECTION_COUNT] = {
    &icon_wifi_32,    &icon_bluetooth_32, &icon_book_open_32, &icon_sun_32,      &icon_moon_32,
    &icon_pointer_32, &icon_library_32,   &icon_blocks_32,    &icon_settings_32,
};
}  // namespace

SettingsListActivity::SettingsListActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("SettingsList", renderer, mappedInput) {}

void SettingsListActivity::onEnter() {
  UiListActivity::onEnter();
  rebuildRows();
}

void SettingsListActivity::onExit() {
  UiListActivity::onExit();
  UITheme::getInstance().reload();  // Re-apply theme in case it was changed
}

// Rebuilds row labels; call when entering and after a section returns (the
// UI language may have changed).
void SettingsListActivity::rebuildRows() {
  for (size_t i = 0; i < SETTINGS_SECTION_COUNT; ++i) {
    auto& item = rowItems_[i];
    item.label = I18N.get(SETTINGS_SECTION_TITLES[i]);
    item.icon = fui::bitmapFromIcon(*SECTION_ICONS[i]);
    item.actionValue = static_cast<int16_t>(i);
  }
}

void SettingsListActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  // Content below the GUI.drawHeader band, above the button hints.
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.items = rowItems_.data();
  props.count = static_cast<uint16_t>(rowItems_.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  // Rows are as tall as a label plus a small second line, giving the icons air.
  const auto& theme = screen.theme();
  const int16_t textHeight = static_cast<int16_t>(screen.target().lineHeight(theme.bodyText.font) +
                                                  screen.target().lineHeight(theme.smallText.font));
  const int16_t paddingY = mappedInput.hasTouch() ? theme.listTouchRowPaddingY : theme.listRowPaddingY;
  props.rowHeight = static_cast<int16_t>(std::max<int16_t>(textHeight, ICON_SIZE) + 2 * paddingY);
  // All rows on one page where a finger still finds them: a little less air when the screen is short.
  constexpr int MIN_ROW_HEIGHT = 56;
  constexpr int BOTTOM_AIR = 24;
  const int space = renderer.getScreenHeight() - metrics.topPadding - metrics.headerHeight - metrics.verticalSpacing -
                    metrics.buttonHintsHeight - BOTTOM_AIR;
  const int fitting = space / static_cast<int>(SETTINGS_SECTION_COUNT);
  if (fitting >= MIN_ROW_HEIGHT && fitting < props.rowHeight) props.rowHeight = static_cast<int16_t>(fitting);
  syncListViewport(screen, props);
  screen.list(props);
}

void SettingsListActivity::activateIndex(const int index) {
  // The section screen replaces this one; a lingering flash would gray an
  // unrelated element on return.
  app.clearTapFlash();
  openSection(static_cast<SettingsSection>(index));
}

void SettingsListActivity::openSection(const SettingsSection section) {
  nav.selected = static_cast<int>(section);
  std::unique_ptr<Activity> activity;
  switch (section) {
    case SettingsSection::Network:
      activity = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput, false);
      break;
    case SettingsSection::Bluetooth:
      activity = makeUniqueNoThrow<BluetoothActivity>(renderer, mappedInput);
      break;
    case SettingsSection::Apps:
      activity = makeUniqueNoThrow<InstalledAppsActivity>(renderer, mappedInput);
      break;
    default:
      activity = makeUniqueNoThrow<SettingsActivity>(renderer, mappedInput, section);
      break;
  }
  if (!activity) {
    LOG_ERR("SETTINGS", "OOM: SettingsActivity");
    return;
  }
  startActivityForResult(std::move(activity), [this, section](const ActivityResult&) {
    // As in the control centre: a joined network stays on, but the scan alone also turns the radio on.
    if (section == SettingsSection::Network && WiFi.status() != WL_CONNECTED && WiFi.getMode() != WIFI_MODE_NULL) {
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
    }
    SETTINGS.saveToFile();
    rebuildRows();
    // A theme change inside the section must restyle this screen too.
    resetUi();
    requestUpdate();
  });
}

void SettingsListActivity::onBackButton() { onGoHome(); }

void SettingsListActivity::drawChrome() {
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight},
                 tr(STR_SETTINGS_TITLE));
}
