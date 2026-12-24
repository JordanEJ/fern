#include "BluetoothActivity.h"

#include <BlePageTurner.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include "BleSettingsActivity.h"
#include "CrossPointSettings.h"
#include "components/UITheme.h"
#include "fern/Bluetooth.h"
#include "fern/Branding.h"
#include "fern/Phone.h"
#include "fontIds.h"

namespace fui = freeink::ui;
namespace bluetooth = fern::bluetooth;
namespace phone = fern::phone;

namespace {
const char* phoneStatus() {
  if (!bluetooth::isOn()) return tr(STR_STATE_OFF);
  switch (phone::state()) {
    case phone::State::Connected:
      return tr(STR_FERN_CONNECTED);
    case phone::State::Connecting:
      return tr(STR_CONNECTING);
    case phone::State::Failed:
      return tr(STR_BT_START_FAILED);
    case phone::State::Off:
    case phone::State::Starting:
    case phone::State::Waiting:
      break;
  }
  return SETTINGS.phoneAddr[0] != '\0' ? tr(STR_FERN_BT_NOT_CONNECTED) : tr(STR_FERN_BT_WAITING);
}
}  // namespace

void BluetoothActivity::onExit() {
  bluetooth::setPairing(false);
  UiListActivity::onExit();
}

uint32_t BluetoothActivity::signature() const {
  return static_cast<uint32_t>(phone::state()) | (bleturner::status().connected ? 16u : 0u) |
         (SETTINGS.phoneAddr[0] != '\0' ? 32u : 0u);
}

void BluetoothActivity::loop() {
  UiListActivity::loop();
  if (millis() - lastPollMs < 300) return;
  lastPollMs = millis();
  // Paired: no other phone may follow.
  if (phoneView && SETTINGS.phoneAddr[0] != '\0') bluetooth::setPairing(false);
  if (signature() == shownSignature) return;
  shownSignature = signature();
  requestUpdate();
}

const char* BluetoothActivity::headerTitle() const {
  return phoneView ? tr(STR_FERN_BT_PHONE) : tr(STR_BT_PAGE_TURNER);
}

int BluetoothActivity::fillRows(Row* out) const {
  Row rows[MAX_ROWS];
  int count = 0;
  if (phoneView) {
    rows[count++] = Row::Status;
    if (SETTINGS.phoneAddr[0] != '\0') rows[count++] = Row::Forget;
  } else {
    rows[count++] = Row::Switch;
    rows[count++] = Row::Music;
    rows[count++] = Row::Remote;
    if (bluetooth::isOn()) {
      rows[count++] = bluetooth::use() == bluetooth::Use::Music ? Row::Phone : Row::Remotes;
    }
  }
  if (out) {
    for (int i = 0; i < count; ++i) out[i] = rows[i];
  }
  return count;
}

void BluetoothActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  Row rows[MAX_ROWS];
  const int count = fillRows(rows);
  const bool paired = SETTINGS.phoneAddr[0] != '\0';
  const char* phoneName = SETTINGS.phoneName[0] != '\0' ? SETTINGS.phoneName : tr(STR_FERN_BT_PHONE);
  for (int i = 0; i < count; ++i) {
    auto& item = items[i];
    item = fui::ListItem{};
    item.actionValue = static_cast<int16_t>(i);
    switch (rows[i]) {
      case Row::Switch:
        item.label = tr(STR_BT_PAGE_TURNER);
        GUI.setCheckboxRow(item, bluetooth::isOn());
        break;
      case Row::Music:
        item.label = tr(STR_FERN_BT_MUSIC);
        item.subtitle = tr(STR_FERN_BT_MUSIC_NOTE);
        GUI.setCheckboxRow(item, bluetooth::use() == bluetooth::Use::Music);
        break;
      case Row::Remote:
        item.label = tr(STR_FERN_BT_REMOTE);
        item.subtitle = tr(STR_FERN_BT_REMOTE_NOTE);
        GUI.setCheckboxRow(item, bluetooth::use() == bluetooth::Use::Remote);
        break;
      case Row::Phone:
        item.label = paired ? phoneName : tr(STR_FERN_BT_PAIR);
        if (paired) item.value = phoneStatus();
        break;
      case Row::Remotes:
        item.label = tr(STR_FERN_BT_REMOTES);
        break;
      case Row::Status:
        item.label = paired ? phoneName : phoneStatus();
        if (paired) item.value = phoneStatus();
        break;
      case Row::Forget:
        item.label = tr(STR_FERN_BT_FORGET);
        break;
    }
  }
  fui::ListProps props;
  props.items = items;
  props.count = static_cast<uint16_t>(count);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void BluetoothActivity::showPhone(const bool open) {
  {
    RenderLock lock(*this);
    phoneView = open;
    nav.reset();
  }
  bluetooth::setPairing(open && SETTINGS.phoneAddr[0] == '\0');
  shownSignature = signature();
  requestUpdate();
}

void BluetoothActivity::openRemotes() {
  auto page = makeUniqueNoThrow<BleSettingsActivity>(renderer, mappedInput);
  if (!page) {
    LOG_ERR("BT", "OOM: BleSettingsActivity");
    return;
  }
  startActivityForResult(std::move(page), [this](const ActivityResult&) { requestUpdate(); });
}

void BluetoothActivity::activateIndex(const int index) {
  using bluetooth::Use;
  Row rows[MAX_ROWS];
  if (index < 0 || index >= fillRows(rows)) return;
  nav.selected = index;
  app.clearTapFlash();
  switch (rows[index]) {
    case Row::Switch:
      // With neither use chosen there is nothing to switch on: music is what it is for by default.
      if (!bluetooth::isOn() && bluetooth::use() == Use::None) {
        bluetooth::setUse(Use::Music);
      } else {
        bluetooth::setOn(!bluetooth::isOn());
      }
      break;
    case Row::Music:
      bluetooth::setUse(bluetooth::use() == Use::Music ? Use::None : Use::Music);
      break;
    case Row::Remote:
      bluetooth::setUse(bluetooth::use() == Use::Remote ? Use::None : Use::Remote);
      break;
    case Row::Phone:
      showPhone(true);
      return;
    case Row::Remotes:
      openRemotes();
      return;
    case Row::Status:
      return;
    case Row::Forget:
      bluetooth::forgetPhone();
      showPhone(false);
      return;
  }
  requestUpdate();
}

void BluetoothActivity::onBackButton() {
  if (phoneView) {
    showPhone(false);
  } else {
    finish();
  }
}

void BluetoothActivity::drawFooter() {
  constexpr int SIDE = 48;
  constexpr int LINE = 60;
  constexpr int MAX_LINES = 2;
  if (phoneView) {
    int top = 250;
    const int width = renderer.getScreenWidth() - 2 * SIDE;
    if (SETTINGS.phoneAddr[0] != '\0') {
      UITheme::drawCenteredWrappedText(renderer, Rect{SIDE, 330, width, LINE}, UI_10_FONT_ID,
                                       tr(STR_FERN_BT_FORGET_NOTE), MAX_LINES);
    } else {
      for (const StrId step : {StrId::STR_FERN_BT_STEP_1, StrId::STR_FERN_BT_STEP_2, StrId::STR_FERN_BT_STEP_3,
                               StrId::STR_FERN_BT_AGAIN}) {
        char text[128];
        snprintf(text, sizeof(text), I18N.get(step), OS_NAME);  // only the second step has a place for it
        UITheme::drawCenteredWrappedText(renderer, Rect{SIDE, top, width, LINE}, UI_10_FONT_ID, text, MAX_LINES);
        top += LINE;
      }
    }
  }
  UiListActivity::drawFooter();
}
