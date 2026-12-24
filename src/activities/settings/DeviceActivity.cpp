#include "DeviceActivity.h"

#include <BoardConfig.h>
#include <HalSystem.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "AboutActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "fern/StatusBar.h"
#include "fern/assets/about.h"

namespace fui = freeink::ui;

namespace {
constexpr int LOGO_TOP = 140;
constexpr int VERSION_TOP = 304;
constexpr int LIST_TOP = 354;
}  // namespace

DeviceActivity::DeviceActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("Device", renderer, mappedInput) {}

const char* DeviceActivity::headerTitle() const { return tr(STR_FERN_DEVICE); }

void DeviceActivity::onEnter() {
  UiListActivity::onEnter();
  // The CrossPoint release this OS is built on: "2.1.0" out of "2.1.0-dev-branch-sha".
  values[0] = CROSSPOINT_VERSION;
  values[0].resize(std::min(values[0].find('-'), values[0].size()));
  values[1] = BoardConfig::isEegoA4() ? "EEGO A4" : BoardConfig::ACTIVE.name;
  values[2] = "-";
#if FREEINK_DEVICE_EEGO_A4
  uint32_t uid = 0;
  if (HalSystem::getEegoUid(uid)) values[2] = std::to_string(uid);
#endif
  constexpr StrId LABELS[ROWS] = {StrId::STR_FERN_CROSSPOINT_VERSION, StrId::STR_FERN_HARDWARE_VERSION, StrId::STR_FERN_DEVICE_INFO};
  for (int i = 0; i < ROWS; ++i) {
    items[i].label = I18N.get(LABELS[i]);
    items[i].value = values[i].c_str();
    items[i].actionValue = static_cast<int16_t>(i);
  }
}

void DeviceActivity::drawChrome() {
  UiListActivity::drawChrome();
  namespace art = fern::art;
  const int width = renderer.getScreenWidth();
  fern::drawArt(renderer, art::LOGO, art::LOGO_W, art::LOGO_H, (width - art::LOGO_W) / 2, LOGO_TOP);
  fern::drawArt(renderer, art::VERSION, art::VERSION_W, art::VERSION_H, (width - art::VERSION_W) / 2, VERSION_TOP);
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
