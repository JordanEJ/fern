#include "HomeButtonSettingsActivity.h"

#include <utility>

#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
// Indices into home_button::FIELDS. Double tap (1) is left out for now.
constexpr int SHOWN[] = {0, 2};
}  // namespace

bool HomeButtonSettingsActivity::handleCustomInput() {
  return optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

void HomeButtonSettingsActivity::activateIndex(int index) {
  if (index < 0 || index >= listCount() || optionPopup.isActive()) return;
  mappedInput.resetHomeButtonInput();
  app.clearTapFlash();
  nav.selected = index;
  const int gesture = SHOWN[index];
  const auto field = home_button::FIELDS[gesture];
  const uint8_t value = SETTINGS.*field;
  // Every action but account sync, which this system leaves out for now.
  std::vector<uint8_t> actions;
  std::vector<const char*> labels;
  int current = 0;
  for (uint8_t action = 0; action < static_cast<uint8_t>(HomeButtonAction::Count); ++action) {
    if (home_button::ACTION_LABELS[action] == StrId::STR_KOSYNC) continue;
    if (action == value) current = static_cast<int>(actions.size());
    actions.push_back(action);
    labels.push_back(I18N.get(home_button::ACTION_LABELS[action]));
  }
  optionPopup.show(I18N.get(home_button::GESTURE_LABELS[gesture]), labels.data(), static_cast<int>(labels.size()), current,
                   [field, actions](const int selected) {
                     SETTINGS.*field = actions[static_cast<size_t>(selected)];
                     SETTINGS.saveToFile();
                   });
  requestUpdate();
}

void HomeButtonSettingsActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

void HomeButtonSettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  for (int i = 0; i < listCount(); ++i) {
    rows[i].label = I18N.get(home_button::GESTURE_LABELS[SHOWN[i]]);
    rows[i].actionValue = static_cast<int16_t>(i);
    const uint8_t value = SETTINGS.*home_button::FIELDS[SHOWN[i]];
    rows[i].value = value < static_cast<uint8_t>(HomeButtonAction::Count) ? I18N.get(home_button::ACTION_LABELS[value])
                                                                          : I18N.get(home_button::ACTION_LABELS[0]);
  }
  fui::ListProps props;
  props.items = rows;
  props.count = listCount();
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  // Keep the gesture name and its current action at the same visual weight.
  props.labelText = screen.theme().smallText;
  // A default smallText style is treated as inherited by screen.list().
  props.labelText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}
