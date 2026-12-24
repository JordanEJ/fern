#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "LuaApp.h"
#include "activities/Activity.h"
#include "components/OptionPopup.h"

// Runs one Lua app. loop() turns input into events; render() hands them to the
// script and draws, so Lua only ever runs on the render task.
class LuaAppActivity final : public Activity {
 public:
  LuaAppActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, AppManifest manifest);
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return app && !failed.load() && app->wantsAwake(); }

 private:
  AppManifest manifest;
  std::unique_ptr<LuaApp> app;
  bool started = false;  // render task only
  std::atomic<bool> failed{false};

  std::mutex mutex;  // guards events and request
  std::vector<AppEvent> events;
  AppRequest request;
  std::atomic<bool> timersQueued{false};

  OptionPopup popup;
  unsigned long lastBackMs = 0;
  int backCount = 0;

  bool holdPending = false;  // a finger went down and may become a hold
  int holdX = 0;
  int holdY = 0;
  unsigned long holdStartMs = 0;

  int lightSteps = 0;  // on/off changes left of a blink
  bool lightWasOn = false;
  unsigned long lightChangedMs = 0;

  void blinkLight();
  bool wasHeld();
  void send(AppEvent event);
  void sendNamed(AppEvent::Type type, const char* name);
  bool runScript();  // false when the app failed
  void renderFault();
  void perform(AppRequest& wanted);
};
