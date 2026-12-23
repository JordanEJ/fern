#pragma once

#include "activities/UiListActivity.h"

// Keeps Bluetooth's place in Settings until there is something to connect.
class BluetoothActivity final : public UiListActivity {
 public:
  BluetoothActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("Bluetooth", renderer, mappedInput) {}

 private:
  int listCount() const override { return 1; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int) override { app.clearTapFlash(); }
  void drawFooter() override;
  const char* headerTitle() const override;

  freeink::ui::ListItem row{};
};
