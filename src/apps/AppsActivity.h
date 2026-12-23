#pragma once

#include <vector>

#include "AppManifest.h"
#include "activities/Activity.h"

// The Apps menu: Stats, then every app on the SD card, nine to a page.
class AppsActivity final : public Activity {
 public:
  AppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput) : Activity("Apps", renderer, mappedInput) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  std::vector<AppManifest> apps;
  int page = 1;
  int pages() const;
  void turn(int step);
  void open(int index);  // 0 = Stats
  void launch(const AppManifest& app);
};
