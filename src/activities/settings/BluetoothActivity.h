#pragma once

#include "activities/UiListActivity.h"

// Bluetooth: the switch, what it is for (an iPhone's music or a page turner), and pairing the iPhone.
class BluetoothActivity final : public UiListActivity {
 public:
  BluetoothActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("Bluetooth", renderer, mappedInput) {}

  void onExit() override;
  void loop() override;

 private:
  enum class Row : uint8_t { Switch, Music, Remote, Phone, Remotes, Status, Forget };
  static constexpr int MAX_ROWS = 5;

  int listCount() const override { return fillRows(nullptr); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
  void drawFooter() override;
  const char* headerTitle() const override;

  // Writes the rows of the current view, and returns how many there are.
  int fillRows(Row* out) const;
  void showPhone(bool open);
  void openRemotes();
  uint32_t signature() const;

  bool phoneView = false;
  uint32_t shownSignature = 0;
  unsigned long lastPollMs = 0;
  freeink::ui::ListItem items[MAX_ROWS]{};
};
