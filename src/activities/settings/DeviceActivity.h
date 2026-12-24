#pragma once

#include <string>

#include "activities/UiListActivity.h"

// The logo and version, then hardware version and the device's ID number. The
// last row opens the full hardware list.
class DeviceActivity final : public UiListActivity {
 public:
  DeviceActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
  void onEnter() override;

 private:
  static constexpr int ROWS = 2;
  int listCount() const override { return ROWS; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override;
  void drawChrome() override;

  std::string values[ROWS];
  freeink::ui::ListItem items[ROWS]{};
};
