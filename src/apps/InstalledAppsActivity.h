#pragma once

#include <vector>

#include "AppManifest.h"
#include "activities/UiListActivity.h"

// Settings > Apps: every app on the SD card and whether it is allowed. A tap
// opens what the app asks for, to change the answer.
class InstalledAppsActivity final : public UiListActivity {
 public:
  InstalledAppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("InstalledApps", renderer, mappedInput) {}
  void onEnter() override;

 private:
  int listCount() const override { return static_cast<int>(items.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override;
  void rebuildRows();

  std::vector<AppManifest> apps;
  std::vector<freeink::ui::ListItem> items;
};
