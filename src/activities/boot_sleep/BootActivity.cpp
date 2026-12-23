#include "BootActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include "fern/Branding.h"
#include "fern/StatusBar.h"
#include "fontIds.h"

void BootActivity::onEnter() {
  Activity::onEnter();

  const auto pageHeight = renderer.getScreenHeight();

  renderer.clearScreen();
  fern::drawNamePlate(renderer);
  renderer.drawCenteredText(SMALL_FONT_ID, pageHeight / 2 + 95, tr(STR_BOOTING));
  renderer.drawCenteredText(SMALL_FONT_ID, pageHeight - 30, OS_VERSION);
  renderer.displayBuffer();
}
