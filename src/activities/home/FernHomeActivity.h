#pragma once
#include <string>

#include "RecentBooksStore.h"
#include "activities/Activity.h"

// Launcher: the current book in the middle, then Books, Apps and Settings.
// Everything fits on one screen, so there is nothing to scroll or page.
class FernHomeActivity final : public Activity {
 public:
  FernHomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool cleanInitialRefresh = false)
      : Activity("Home", renderer, mappedInput), cleanRefresh(cleanInitialRefresh) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isHomeActivity() const override { return true; }

 private:
  enum Item { NONE = -1, BOOK = 0, BOOKS, APPS, SETTINGS_MENU, ITEM_COUNT };

  void loadBook();
  void loadCover();
  void activate(int item);
  int itemAt(int x, int y) const;
  void drawCover();
  void drawButton(int item, const uint8_t* icon, const char* label);

  RecentBook book;
  bool hasBook = false;
  int progress = -1;
  std::string coverPath;
  bool coverTried = false;
  std::string detail;
  // Side-key focus; NONE until a key is used, so touch users never see it.
  int focus = NONE;
  bool cleanRefresh;
};
