#include "AppIcon.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalStorage.h>

#include "AppManifest.h"
#include "fern/StatusBar.h"
#include "fontIds.h"

namespace appicon {

void draw(const GfxRenderer& renderer, const AppManifest& app, const int cx, const int cy) {
  if (!app.icon.empty()) {
    HalFile file;
    if (Storage.openFileForRead("APPS", app.filePath(app.icon), file)) {
      Bitmap bitmap(file);
      if (bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.getWidth() <= SIZE && bitmap.getHeight() <= SIZE) {
        const int x = cx - bitmap.getWidth() / 2;
        const int y = cy - bitmap.getHeight() / 2;
        if (bitmap.is1Bit() ? renderer.drawBitmap1Bit(bitmap, x, y, SIZE, SIZE)
                            : renderer.drawBitmap(bitmap, x, y, SIZE, SIZE)) {
          return;
        }
      }
    }
  }
  renderer.fillRoundedRect(cx - 26, cy - 26, 52, 52, 14, Color::Black);
  // First letter, whole even when it takes several bytes.
  size_t length = 1;
  while (length < app.name.size() && (static_cast<unsigned char>(app.name[length]) & 0xC0) == 0x80) ++length;
  fern::drawTextOnLine(renderer, NOTOSANS_16_FONT_ID, cx, cy, app.name.substr(0, length).c_str(), true, true, false);
}

void drawStats(const GfxRenderer& renderer, const int cx, const int cy) {
  renderer.fillRect(cx - 22, cy + 2, 12, 20, true);
  renderer.fillRect(cx - 6, cy - 14, 12, 36, true);
  renderer.fillRect(cx + 10, cy - 6, 12, 28, true);
}

}  // namespace appicon
