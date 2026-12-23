#include "AppPermissionActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <vector>

#include "AppIcon.h"
#include "AppStore.h"
#include "MappedInputManager.h"
#include "fern/StatusBar.h"
#include "fontIds.h"

namespace {
constexpr int BUTTON_Y = 632;
constexpr int BUTTON_H = 62;
constexpr int SCREEN_CX = 276;
}  // namespace

void AppPermissionActivity::onEnter() {
  Activity::onEnter();
  requestUpdate();
}

void AppPermissionActivity::answer(const bool allowed) {
  appstore::setGrant(app, allowed);
  ActivityResult result;
  result.data = MenuResult{allowed ? 1 : 0};
  setResult(std::move(result));
  finish();
}

void AppPermissionActivity::loop() {
  // Leaving without an answer decides nothing: the app asks again next time.
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
    finish();
    return;
  }
  int x = 0;
  int y = 0;
  if (!mappedInput.wasScreenTapped(x, y) || y < BUTTON_Y || y > BUTTON_Y + BUTTON_H) return;
  if (x >= 40 && x < 268) answer(false);
  if (x >= 284 && x < 512) answer(true);
}

void AppPermissionActivity::render(RenderLock&&) {
  renderer.clearScreen();
  fern::drawStatusBar(renderer);
  appicon::draw(renderer, app, SCREEN_CX, 146);
  char text[96];
  if (manage) {
    snprintf(text, sizeof(text), "%s", app.name.c_str());
  } else {
    snprintf(text, sizeof(text), tr(STR_FERN_INSTALL), app.name.c_str());
  }
  fern::drawTextOnLine(renderer, NOTOSANS_16_FONT_ID, SCREEN_CX, 216, text, true, true);
  snprintf(text, sizeof(text), tr(STR_FERN_APP_FROM_CARD), app.version.c_str());
  fern::drawTextOnLine(renderer, UI_10_FONT_ID, SCREEN_CX, 256, text, true);

  struct Row {
    std::string label;
    const char* note;
  };
  std::vector<Row> rows;
  if (!app.sites.empty()) rows.push_back({tr(STR_FERN_PERM_WIFI), tr(STR_FERN_PERM_WIFI_NOTE)});
  for (const auto& site : app.sites) {
    const std::string host = site.substr(site.find("//") + 2);
    snprintf(text, sizeof(text), tr(STR_FERN_PERM_SITE), host.c_str());
    rows.push_back({text, AppManifest::isLocalHost(host) ? tr(STR_FERN_PERM_LOCAL) : tr(STR_FERN_PERM_INTERNET)});
  }
  if (app.storage) rows.push_back({tr(STR_FERN_PERM_STORAGE), tr(STR_FERN_PERM_STORAGE_NOTE)});
  if (app.keepAwake) rows.push_back({tr(STR_FERN_PERM_AWAKE), tr(STR_FERN_PERM_AWAKE_NOTE)});

  fern::drawTextOnLine(renderer, UI_12_FONT_ID, 48, 318, rows.empty() ? tr(STR_FERN_APP_NOTHING) : tr(STR_FERN_APP_WANTS),
                       false, true);
  // Every request is on this one page: long lists drop the notes to fit.
  const int count = static_cast<int>(rows.size());
  const bool notes = count <= 3;
  const int pitch = notes ? 78 : std::min(60, 250 / std::max(1, count));
  int y = 366;
  for (const auto& row : rows) {
    renderer.fillRoundedRect(50, y - 6, 12, 12, 6, Color::Black);
    const std::string label = renderer.truncatedText(UI_12_FONT_ID, row.label.c_str(), 422);
    fern::drawTextOnLine(renderer, UI_12_FONT_ID, 82, y, label.c_str(), false);
    if (notes) fern::drawTextOnLine(renderer, UI_10_FONT_ID, 82, y + 29, row.note, false);
    y += pitch;
  }

  renderer.drawRoundedRect(40, BUTTON_Y, 228, BUTTON_H, 2, 14, true);
  fern::drawTextOnLine(renderer, UI_12_FONT_ID, 154, BUTTON_Y + 31, tr(STR_FERN_DONT_ALLOW), true);
  renderer.fillRoundedRect(284, BUTTON_Y, 228, BUTTON_H, 14, Color::Black);
  fern::drawTextOnLine(renderer, UI_12_FONT_ID, 398, BUTTON_Y + 31, tr(STR_FERN_ALLOW), true, true, false);
  renderer.displayBuffer();
}
