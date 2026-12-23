#include "AppsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "AppIcon.h"
#include "AppPermissionActivity.h"
#include "AppStore.h"
#include "LuaAppActivity.h"
#include "MappedInputManager.h"
#include "StatsActivity.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"
#include "fern/Pager.h"
#include "fern/StatusBar.h"
#include "fontIds.h"

namespace {
constexpr int PER_PAGE = 9;
constexpr int COLUMNS = 3;
constexpr int TILE_X = 40;
constexpr int TILE_Y = 146;
constexpr int TILE_W = 144;
constexpr int TILE_H = 148;
constexpr int STEP_X = 164;
constexpr int STEP_Y = 176;
// Leaving an app comes back to the page it was opened from.
int lastPage = 1;
}  // namespace

int AppsActivity::pages() const { return (static_cast<int>(apps.size()) + PER_PAGE) / PER_PAGE; }

void AppsActivity::onEnter() {
  Activity::onEnter();
  apps = appstore::scan();
  page = std::clamp(lastPage, 1, pages());
  requestUpdate();
}

void AppsActivity::turn(const int step) {
  const int next = std::clamp(page + step, 1, pages());
  if (next == page) return;
  page = next;
  lastPage = page;
  requestUpdate();
}

void AppsActivity::loop() {
  using Button = MappedInputManager::Button;
  using SwipeDir = MappedInputManager::SwipeDir;
  if (mappedInput.wasReleased(Button::Back)) {
    lastPage = 1;
    activityManager.goHome();
    return;
  }
  if (mappedInput.wasPressed(Button::Down)) turn(1);
  if (mappedInput.wasPressed(Button::Up)) turn(-1);
  const SwipeDir swipe = mappedInput.wasSwipe();
  if (swipe == SwipeDir::Up || swipe == SwipeDir::Left) turn(1);
  if (swipe == SwipeDir::Down || swipe == SwipeDir::Right) turn(-1);

  int x = 0;
  int y = 0;
  if (!mappedInput.wasScreenTapped(x, y)) return;
  if (const int step = fern::pagerStep(page, pages(), x, y)) {
    turn(step);
    return;
  }
  if (x < TILE_X || y < TILE_Y) return;
  const int column = (x - TILE_X) / STEP_X;
  const int row = (y - TILE_Y) / STEP_Y;
  if (column >= COLUMNS || row >= PER_PAGE / COLUMNS || (x - TILE_X) % STEP_X >= TILE_W || (y - TILE_Y) % STEP_Y >= TILE_H)
    return;
  open((page - 1) * PER_PAGE + row * COLUMNS + column);
}

void AppsActivity::open(const int index) {
  if (index > static_cast<int>(apps.size())) return;
  if (index == 0) {
    activityManager.replaceActivity(std::make_unique<StatsActivity>(renderer, mappedInput));
    return;
  }
  const AppManifest& app = apps[static_cast<size_t>(index) - 1];
  if (appstore::grantFor(app) == appstore::Grant::Allowed) {
    launch(app);
    return;
  }
  auto prompt = makeUniqueNoThrow<AppPermissionActivity>(renderer, mappedInput, app);
  if (!prompt) {
    LOG_ERR("APPS", "OOM: permission screen");
    return;
  }
  startActivityForResult(std::move(prompt), [this, index](const ActivityResult& result) {
    const auto* answer = std::get_if<MenuResult>(&result.data);
    if (!result.isCancelled && answer && answer->action == 1) launch(apps[static_cast<size_t>(index) - 1]);
  });
}

void AppsActivity::launch(const AppManifest& app) {
  auto activity = makeUniqueNoThrow<LuaAppActivity>(renderer, mappedInput, app);
  if (!activity) {
    LOG_ERR("APPS", "OOM: %s", app.id.c_str());
    return;
  }
  activityManager.replaceActivity(std::move(activity));
}

void AppsActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight},
                 tr(STR_FERN_APPS));
  const int total = static_cast<int>(apps.size()) + 1;
  const int first = (page - 1) * PER_PAGE;
  for (int i = 0; i < PER_PAGE && first + i < total; ++i) {
    const int x = TILE_X + STEP_X * (i % COLUMNS);
    const int y = TILE_Y + STEP_Y * (i / COLUMNS);
    const int cx = x + TILE_W / 2;
    renderer.drawRoundedRect(x, y, TILE_W, TILE_H, 2, 14, true);
    const bool stats = first + i == 0;
    if (stats) {
      appicon::drawStats(renderer, cx, y + 58);
    } else {
      appicon::draw(renderer, apps[static_cast<size_t>(first + i) - 1], cx, y + 58);
    }
    const std::string label = renderer.truncatedText(
        UI_12_FONT_ID, stats ? tr(STR_FERN_STATS) : apps[static_cast<size_t>(first + i) - 1].name.c_str(), TILE_W - 16);
    fern::drawTextOnLine(renderer, UI_12_FONT_ID, cx, y + 118, label.c_str(), true);
  }
  if (apps.empty()) {
    fern::drawTextOnLine(renderer, UI_12_FONT_ID, 276, 420, tr(STR_FERN_NO_APPS), true, true);
    fern::drawTextOnLine(renderer, UI_10_FONT_ID, 276, 456, tr(STR_FERN_NO_APPS_HINT), true);
  }
  if (pages() > 1) fern::drawPager(renderer, page, pages());
  renderer.displayBuffer();
}
