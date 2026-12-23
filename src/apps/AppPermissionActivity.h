#pragma once

#include "AppManifest.h"
#include "activities/Activity.h"

// "Install Dreeve?": what an app asks for, with Allow and Don't allow. Saves the
// answer; the result's action is 1 when allowed.
class AppPermissionActivity final : public Activity {
 public:
  // manage: opened from Settings for an app the user has already answered for.
  AppPermissionActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, AppManifest app, bool manage = false)
      : Activity("AppPermission", renderer, mappedInput), app(std::move(app)), manage(manage) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  AppManifest app;
  bool manage;
  void answer(bool allowed);
};
