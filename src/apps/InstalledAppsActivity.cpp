#include "InstalledAppsActivity.h"

#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include "AppPermissionActivity.h"
#include "AppStore.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

const char* InstalledAppsActivity::headerTitle() const { return tr(STR_FERN_APPS); }

void InstalledAppsActivity::onEnter() {
  UiListActivity::onEnter();
  apps = appstore::scan();
  rebuildRows();
}

void InstalledAppsActivity::rebuildRows() {
  items.clear();
  for (size_t i = 0; i < apps.size(); ++i) {
    fui::ListItem item;
    item.label = apps[i].name.c_str();
    const appstore::Grant grant = appstore::grantFor(apps[i]);
    item.value = grant == appstore::Grant::Allowed  ? tr(STR_FERN_ALLOWED)
                 : grant == appstore::Grant::Denied ? tr(STR_FERN_BLOCKED)
                                                    : tr(STR_FERN_NEW_APP);
    item.actionValue = static_cast<int16_t>(i);
    items.push_back(item);
  }
  if (apps.empty()) {
    fui::ListItem item;
    item.label = tr(STR_FERN_NO_APPS);
    item.subtitle = tr(STR_FERN_NO_APPS_HINT);
    items.push_back(item);
  }
}

void InstalledAppsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  fui::ListProps props;
  props.items = items.data();
  props.count = static_cast<uint16_t>(items.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void InstalledAppsActivity::activateIndex(const int index) {
  app.clearTapFlash();
  if (index < 0 || index >= static_cast<int>(apps.size())) return;
  auto activity =
      makeUniqueNoThrow<AppPermissionActivity>(renderer, mappedInput, apps[static_cast<size_t>(index)], /*manage=*/true);
  if (!activity) {
    LOG_ERR("APPS", "OOM: permission screen");
    return;
  }
  startActivityForResult(std::move(activity), [this](const ActivityResult&) {
    RenderLock lock;
    rebuildRows();
  });
}
