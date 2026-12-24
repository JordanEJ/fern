#include "DeviceActivity.h"

#include <BoardConfig.h>
#include <HalSystem.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <cstdio>

#include "AboutActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "fern/Branding.h"
#include "fern/StatusBar.h"

namespace fui = freeink::ui;

namespace {
constexpr int LOGO_CENTER_Y = 196;
constexpr int VERSION_CENTER_Y = 262;
constexpr int LIST_TOP = 306;
}  // namespace

DeviceActivity::DeviceActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("Device", renderer, mappedInput) {}

const char* DeviceActivity::headerTitle() const { return tr(STR_FERN_DEVICE); }

void DeviceActivity::onEnter() {
  UiListActivity::onEnter();
  values[0] = BoardConfig::isEegoA4() ? "EEGO A4" : BoardConfig::ACTIVE.name;
  values[1] = "-";
#if FREEINK_DEVICE_EEGO_A4
  uint32_t uid = 0;
  if (HalSystem::getEegoUid(uid)) values[1] = std::to_string(uid);
#endif
  constexpr StrId LABELS[ROWS] = {StrId::STR_FERN_HARDWARE_VERSION, StrId::STR_FERN_DEVICE_INFO};
  for (int i = 0; i < ROWS; ++i) {
    items[i].label = I18N.get(LABELS[i]);
    items[i].value = values[i].c_str();
    items[i].actionValue = static_cast<int16_t>(i);
  }
}

void DeviceActivity::drawChrome() {
  UiListActivity::drawChrome();
  fern::drawNamePlate(renderer, LOGO_CENTER_Y);
  const std::string version = std::string(tr(STR_VERSION)) + " " OS_VERSION;
  fern::drawTextOnLine(renderer, UI_12_FONT_ID, renderer.getScreenWidth() / 2, VERSION_CENTER_Y, version.c_str(), true);
}

void DeviceActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{LIST_TOP, 0, static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  fui::ListProps props;
  props.items = items;
  props.count = ROWS;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void DeviceActivity::activateIndex(const int index) {
  app.clearTapFlash();
  if (index != ROWS - 1) return;
  auto activity = makeUniqueNoThrow<AboutActivity>(renderer, mappedInput);
  if (!activity) {
    LOG_ERR("SET", "OOM: AboutActivity");
    return;
  }
  startActivityForResult(std::move(activity), nullptr);
}
