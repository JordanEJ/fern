#pragma once

#include <cstdint>
#include <string>

#include "activities/Activity.h"

// Reading statistics on one page, from the reading sessions the reader records.
class StatsActivity final : public Activity {
 public:
  StatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput) : Activity("Stats", renderer, mappedInput) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  uint32_t week[7] = {};  // seconds, Monday first
  int weekday = 0;        // today, 0 = Monday
  uint32_t today = 0;
  uint64_t total = 0;
  int daysRead = 0;
  int streak = 0;
  std::string lastBook;
  uint32_t lastBookSeconds = 0;
  void load();
};
