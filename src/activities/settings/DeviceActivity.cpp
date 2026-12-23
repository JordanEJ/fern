#include "DeviceActivity.h"

#include <BoardConfig.h>
#include <HalSystem.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <cstdio>

#include "AboutActivity.h"
#include "components/UITheme.h"
#include "fern/Branding.h"

namespace fui = freeink::ui;

DeviceActivity::DeviceActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("Device", renderer, mappedInput) {}

const char* DeviceActivity::headerTitle() const { return tr(STR_FERN_DEVICE); }

void DeviceActivity::onEnter() {
  UiListActivity::onEnter();
  values[0] = OS_NAME " " OS_VERSION;
  values[1] = BoardConfig::isEegoA4() ? "EEGO A4" : BoardConfig::ACTIVE.name;
  values[2] = "-";
#if FREEINK_DEVICE_EEGO_A4
  uint32_t uid = 0;
  if (HalSystem::getEegoUid(uid)) values[2] = std::to_string(uid);
#endif
  constexpr StrId LABELS[ROWS] = {StrId::STR_FERN_SYSTEM_VERSION, StrId::STR_FERN_HARDWARE_VERSION,
                                  StrId::STR_FERN_DEVICE_INFO};
  for (int i = 0; i < ROWS; ++i) {
    items[i].label = I18N.get(LABELS[i]);
    items[i].value = values[i].c_str();
    items[i].actionValue = static_cast<int16_t>(i);
  }
}

void DeviceActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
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
