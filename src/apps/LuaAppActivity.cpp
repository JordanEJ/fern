#include "LuaAppActivity.h"

#include <GfxRenderer.h>
#include <HalFrontlight.h>
#include <HalGPIO.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdlib>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/HeaderBackTapTarget.h"
#include "components/UITheme.h"
#include "fern/StatusBar.h"
#include "fontIds.h"

namespace {
// However an app treats Back, this many presses in a row leave it.
constexpr int FORCED_EXIT_BACKS = 3;
constexpr unsigned long FORCED_EXIT_GAP_MS = 1500;
constexpr size_t MAX_EVENTS = 32;
constexpr unsigned long HOLD_MS = 500;
constexpr int HOLD_SLOP = 50;  // below the 60 of a swipe
}  // namespace

LuaAppActivity::LuaAppActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, AppManifest manifest)
    : Activity("LuaApp", renderer, mappedInput), manifest(std::move(manifest)) {
  app = makeUniqueNoThrow<LuaApp>(this->manifest, renderer);
  if (!app) LOG_ERR("APPS", "OOM: %s", this->manifest.id.c_str());
}

void LuaAppActivity::onEnter() {
  Activity::onEnter();
  requestUpdate();
}

void LuaAppActivity::onExit() {
  if (lightSteps > 0) Frontlight.setOn(lightWasOn);
  popup.dismiss();
  app.reset();
  Activity::onExit();
}

void LuaAppActivity::blinkLight() {
  constexpr unsigned long STEP_MS = 300;
  if (const int blinks = app->takeBlinks(); blinks > 0 && Frontlight.present()) {
    if (lightSteps == 0) lightWasOn = Frontlight.isOn();
    lightSteps = blinks * 2;
    lightChangedMs = millis() - STEP_MS;
  }
  if (lightSteps == 0 || millis() - lightChangedMs < STEP_MS) return;
  lightChangedMs = millis();
  // An even number of changes ends where it began.
  Frontlight.setOn((lightSteps % 2 == 0) != lightWasOn);
  LOG_DBG("APPS", "light %s", Frontlight.isOn() ? "on" : "off");
  --lightSteps;
}

void LuaAppActivity::send(AppEvent event) {
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (events.size() >= MAX_EVENTS) return;
    events.push_back(std::move(event));
  }
  requestUpdate();
}

void LuaAppActivity::sendNamed(const AppEvent::Type type, const char* name) {
  AppEvent event;
  event.type = type;
  event.text = name;
  send(std::move(event));
}

// True once for a finger held at holdX, holdY. The SDK's long press allows only 28 px of movement,
// less than a finger resting on the glass drifts, and then reports a tap.
bool LuaAppActivity::wasHeld() {
  if (!app->wantsHold()) return false;
  if (mappedInput.wasScreenTouchPressed(holdX, holdY)) {
    holdStartMs = millis();
    holdPending = !HeaderBackTapTarget::contains(holdX, holdY);
  }
  if (!holdPending) return false;
  int x = 0;
  int y = 0;
  if (!mappedInput.isScreenTouchHeld(x, y) || std::abs(x - holdX) > HOLD_SLOP || std::abs(y - holdY) > HOLD_SLOP) {
    holdPending = false;
    return false;
  }
  if (millis() - holdStartMs < HOLD_MS) return false;
  holdPending = false;
  gpio.suppressTouchContact();  // lifting the finger is not a tap
  return true;
}

void LuaAppActivity::loop() {
  using Button = MappedInputManager::Button;
  using SwipeDir = MappedInputManager::SwipeDir;
  if (!app) {
    activityManager.goToApps();
    return;
  }
  blinkLight();
  if (popup.handleInput(mappedInput, [this] { requestUpdate(); })) {
    holdPending = false;
    return;
  }

  if (mappedInput.wasReleased(Button::Back)) {
    const unsigned long now = millis();
    backCount = now - lastBackMs < FORCED_EXIT_GAP_MS ? backCount + 1 : 1;
    lastBackMs = now;
    if (failed.load() || backCount >= FORCED_EXIT_BACKS) {
      activityManager.goToApps();
      return;
    }
    AppEvent event;
    event.type = AppEvent::Type::Back;
    send(std::move(event));
    return;
  }

  int x = 0;
  int y = 0;
  if (failed.load()) {
    if (mappedInput.wasScreenTapped(x, y) || mappedInput.wasReleased(Button::Confirm)) activityManager.goToApps();
    return;
  }

  AppRequest wanted;
  {
    std::lock_guard<std::mutex> lock(mutex);
    std::swap(wanted, request);
  }
  if (wanted.type != AppRequest::Type::None) {
    perform(wanted);
    return;
  }

  if (wasHeld()) {
    AppEvent event;
    event.type = AppEvent::Type::Hold;
    event.x = holdX;
    event.y = holdY;
    send(std::move(event));
  } else if (mappedInput.wasScreenTapped(x, y)) {
    AppEvent event;
    event.x = x;
    event.y = y;
    send(std::move(event));
  }
  switch (mappedInput.wasSwipe()) {
    case SwipeDir::Up: sendNamed(AppEvent::Type::Swipe, "up"); break;
    case SwipeDir::Down: sendNamed(AppEvent::Type::Swipe, "down"); break;
    case SwipeDir::Left: sendNamed(AppEvent::Type::Swipe, "left"); break;
    case SwipeDir::Right: sendNamed(AppEvent::Type::Swipe, "right"); break;
    case SwipeDir::None: break;
  }
  if (mappedInput.wasPressed(Button::Down)) sendNamed(AppEvent::Type::Key, "next");
  if (mappedInput.wasPressed(Button::Up)) sendNamed(AppEvent::Type::Key, "previous");
  if (mappedInput.wasReleased(Button::Confirm)) sendNamed(AppEvent::Type::Key, "confirm");

  AppEvent reply;
  // Leaves room for the user's taps, and lets a long download wait until the app has caught up.
  const auto roomForReply = [this] {
    std::lock_guard<std::mutex> lock(mutex);
    return events.size() < MAX_EVENTS / 2;
  };
  while (roomForReply() && app->pollNet(reply)) send(std::move(reply));
  if (app->timerDue() && !timersQueued.exchange(true)) requestUpdate();
}

void LuaAppActivity::perform(AppRequest& wanted) {
  const int callback = wanted.callback;
  switch (wanted.type) {
    case AppRequest::Type::Exit:
      activityManager.goToApps();
      return;
    case AppRequest::Type::Prompt: {
      auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, std::move(wanted.title),
                                                               std::move(wanted.text), 500);
      if (!keyboard) {
        LOG_ERR("APPS", "OOM: keyboard");
        return;
      }
      startActivityForResult(std::move(keyboard), [this, callback](const ActivityResult& result) {
        AppEvent event;
        event.type = AppEvent::Type::Answer;
        event.x = callback;
        if (const auto* typed = std::get_if<KeyboardResult>(&result.data); typed && !result.isCancelled) {
          event.text = typed->text;
          event.typed = true;
        }
        send(std::move(event));
      });
      return;
    }
    case AppRequest::Type::Menu: {
      std::vector<const char*> labels;
      labels.reserve(wanted.options.size());
      for (const auto& option : wanted.options) labels.push_back(option.c_str());
      popup.show(wanted.title.c_str(), labels.data(), static_cast<int>(labels.size()), -1, [this, callback](const int i) {
        AppEvent event;
        event.type = AppEvent::Type::Answer;
        event.x = callback;
        event.y = i + 1;
        send(std::move(event));
      });
      requestUpdate();
      return;
    }
    case AppRequest::Type::None: return;
  }
}

bool LuaAppActivity::runScript() {
  // A request with nothing behind it comes from outside, such as a panel that closed over
  // the app: the screen has to be drawn again.
  bool outside = !started;
  if (!started) {
    started = true;
    if (!app->start()) return false;
  }
  std::vector<AppEvent> batch;
  {
    std::lock_guard<std::mutex> lock(mutex);
    std::swap(batch, events);
  }
  if (batch.empty() && !timersQueued.load()) outside = true;
  for (const auto& event : batch) {
    if (!app->handle(event)) return false;
  }
  if (timersQueued.exchange(false) && !app->runTimers()) return false;
  if (outside || app->redrawWanted()) {
    renderer.clearScreen();
    if (!app->draw()) return false;
    renderer.displayBuffer(app->takeFullRefresh() ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  }
#ifndef SIMULATOR
  // Lua shares this task's stack with drawing: note each new low.
  static UBaseType_t lowest = 24 * 1024;
  if (const UBaseType_t left = uxTaskGetStackHighWaterMark(nullptr); left < lowest) {
    lowest = left;
    LOG_INF("APPS", "%s: render stack has %u bytes to spare", manifest.id.c_str(), static_cast<unsigned>(left));
  }
#endif
  AppRequest wanted = app->takeRequest();
  if (wanted.type != AppRequest::Type::None) {
    std::lock_guard<std::mutex> lock(mutex);
    request = std::move(wanted);
  }
  return true;
}

void LuaAppActivity::render(RenderLock&&) {
  if (!app) return;
  if (popup.processRender(renderer, mappedInput)) return;
  if (!failed.load() && !runScript()) {
    LOG_ERR("APPS", "%s stopped: %s", manifest.id.c_str(), app->fault().c_str());
    failed = true;
  }
  if (failed.load()) renderFault();
}

void LuaAppActivity::renderFault() {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  char title[64];
  snprintf(title, sizeof(title), tr(STR_FERN_APP_STOPPED), manifest.name.c_str());
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight}, title);
  int y = 150;
  for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, app->fault().c_str(), 456, 14)) {
    renderer.drawText(UI_10_FONT_ID, 48, y, line.c_str());
    y += renderer.getLineHeight(UI_10_FONT_ID);
  }
  renderer.fillRoundedRect(40, 632, 472, 62, 14, Color::Black);
  fern::drawTextOnLine(renderer, UI_12_FONT_ID, 276, 663, tr(STR_FERN_CLOSE), true, true, false);
  renderer.displayBuffer();
}
