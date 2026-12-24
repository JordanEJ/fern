#include "FernHomeActivity.h"

#include <Bitmap.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>
#include <Txt.h>
#include <Xtc.h>

#include <algorithm>
#include <cstdio>

#include "CrossPointSettings.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"
#include "fern/StatusBar.h"
#include "fern/assets/launcher.h"
#include "fontIds.h"
#include "util/BookProgress.h"

namespace {
namespace art = fern::art;

constexpr int SCREEN_W = 552;
constexpr int SCREEN_H = 768;
constexpr int COVER_W = 160;
constexpr int COVER_H = 226;
constexpr int COVER_CENTER_Y = 225;
constexpr int COVER_FRAME = 9;
constexpr int TITLE_Y = 390;
constexpr int DETAIL_Y = 431;
constexpr int BAR_X = 186;
constexpr int BAR_Y = 458;
constexpr int BAR_W = 180;
constexpr int BAR_H = 7;
constexpr int BUTTON_W = 128;
constexpr int BUTTON_H = 126;
constexpr int BUTTON_GAP = 28;
constexpr int BUTTON_Y = 574;
constexpr int BUTTON_X = (SCREEN_W - 3 * BUTTON_W - 2 * BUTTON_GAP) / 2;
constexpr int BUTTON_RADIUS = 13;
constexpr int TEXT_W = 400;

void drawInk(const GfxRenderer& renderer, const uint8_t* bits, const int w, const int h, const int x, const int y,
             const bool black = true) {
  const int rowBytes = (w + 7) / 8;
  for (int row = 0; row < h; ++row) {
    for (int col = 0; col < w; ++col) {
      if ((bits[row * rowBytes + (col >> 3)] >> (7 - (col & 7))) & 1) renderer.drawPixel(x + col, y + row, black);
    }
  }
}

int buttonX(const int slot) { return BUTTON_X + slot * (BUTTON_W + BUTTON_GAP); }
}  // namespace

void FernHomeActivity::onEnter() {
  Activity::onEnter();
  loadBook();
  requestUpdate();
}

void FernHomeActivity::loadBook() {
  hasBook = false;
  for (const RecentBook& recent : RECENT_BOOKS.getBooks()) {
    if (RecentBooksStore::isMissing(recent)) continue;
    book = recent;
    hasBook = true;
    break;
  }
  if (!hasBook) return;
  progress = loadBookProgress(book.path);

  std::string chapter;
  if (progress >= 0 && FsHelpers::hasReflowableBookExtension(book.path)) {
    // Epub exceeds the task stack budget.
    auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
    HalFile file;
    uint8_t data[2]{};
    if (epub && epub->load(false, true) &&
        Storage.openFileForRead("HOME", epub->getCachePath() + "/progress.bin", file) && file.read(data, 2) == 2) {
      const int toc = epub->getTocIndexForSpineIndex(data[0] | (data[1] << 8));
      if (toc >= 0 && toc < epub->getTocItemsCount()) chapter = epub->getTocItem(toc).title;
    }
  }
  if (progress < 0) {
    detail = book.author;
    return;
  }
  char read[32];
  snprintf(read, sizeof(read), tr(STR_FERN_PERCENT_READ), progress);
  if (chapter.empty()) {
    detail = read;
    return;
  }
  const std::string tail = std::string(" \xc2\xb7 ") + read;
  detail = renderer.truncatedText(UI_10_FONT_ID, chapter.c_str(),
                                  TEXT_W - renderer.getTextWidth(UI_10_FONT_ID, tail.c_str())) +
           tail;
}

void FernHomeActivity::loadCover() {
  coverTried = true;
  coverPath.clear();
  if (FsHelpers::hasReflowableBookExtension(book.path)) {
    auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
    if (!epub) return;
    const std::string path = epub->getThumbBmpPath(COVER_H);
    if (Storage.exists(path.c_str()) || epub->generateThumbBmpFromSource(COVER_H)) coverPath = path;
  } else if (FsHelpers::hasXtcExtension(book.path)) {
    auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
    if (!xtc) return;
    const std::string path = xtc->getThumbBmpPath(COVER_H);
    if (Storage.exists(path.c_str()) || (xtc->load() && xtc->generateThumbBmp(COVER_H))) coverPath = path;
  }
}

int FernHomeActivity::itemAt(const int x, const int y) const {
  if (hasBook && y >= 90 && y < 490 && x >= 70 && x < SCREEN_W - 70) return BOOK;
  // Half the gap belongs to each neighbour, so a near miss still lands.
  if (y >= BUTTON_Y - 20 && y < BUTTON_Y + BUTTON_H + 24) {
    const int slot = (x - BUTTON_X + BUTTON_GAP / 2) / (BUTTON_W + BUTTON_GAP);
    if (x >= BUTTON_X - BUTTON_GAP / 2 && slot < 3) return BOOKS + slot;
  }
  return NONE;
}

void FernHomeActivity::activate(const int item) {
  switch (item) {
    case BOOK:
      if (hasBook) activityManager.goToReader(book.path);
      break;
    case BOOKS:
      activityManager.goToLibrary();
      break;
    case APPS:
      activityManager.goToApps();
      break;
    case SETTINGS_MENU:
      activityManager.goToSettings();
      break;
    default:
      break;
  }
}

void FernHomeActivity::loop() {
  int x = 0;
  int y = 0;
  if (mappedInput.wasScreenTapped(x, y)) {
    const int item = itemAt(x, y);
    if (item != NONE) {
      haptic_feedback::touchAction();
      activate(item);
    }
    return;
  }

  // The side keys only choose something when a key can also open it.
  const int step = mappedInput.wasPressed(MappedInputManager::Button::NavNext)       ? 1
                   : mappedInput.wasPressed(MappedInputManager::Button::NavPrevious) ? -1
                                                                                     : 0;
  if (step != 0 && SETTINGS.shortPwrBtn == CrossPointSettings::PWR_CONFIRM) {
    const int first = hasBook ? BOOK : BOOKS;
    const int count = ITEM_COUNT - first;
    focus = focus == NONE ? (step > 0 ? first : ITEM_COUNT - 1) : first + (focus - first + step + count) % count;
    requestUpdate();
    return;
  }
  if (focus != NONE && mappedInput.wasReleased(MappedInputManager::Button::Confirm)) activate(focus);
}

void FernHomeActivity::drawCover() {
  int w = COVER_W;
  int h = COVER_H;
  HalFile file;
  Bitmap bitmap{file};
  const bool haveArt = !coverPath.empty() && Storage.openFileForRead("HOME", coverPath, file) &&
                       bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.getWidth() > 0 && bitmap.getHeight() > 0;
  // The frame hugs the art, so a cover is never cropped or rescaled.
  if (haveArt) {
    w = std::min(bitmap.getWidth(), COVER_W);
    h = std::min(bitmap.getHeight(), COVER_H);
  }
  const int x = (SCREEN_W - w) / 2;
  const int y = COVER_CENTER_Y - h / 2;
  const int frame = focus == BOOK ? 5 : 2;
  renderer.fillRect(x - COVER_FRAME, y - COVER_FRAME, w + 2 * COVER_FRAME, h + 2 * COVER_FRAME, false);
  for (int i = 0; i < frame; ++i) {
    renderer.drawRect(x - COVER_FRAME + i, y - COVER_FRAME + i, w + 2 * (COVER_FRAME - i), h + 2 * (COVER_FRAME - i));
  }
  if (!haveArt || !renderer.drawBitmap1Bit(bitmap, x, y, w, h)) {
    GUI.drawCoverPlaceholder(renderer, Rect{x, y, w, h});
  }
}

void FernHomeActivity::drawButton(const int item, const uint8_t* icon, const char* label) {
  const int x = buttonX(item - BOOKS);
  const bool focused = focus == item;
  renderer.fillRoundedRect(x, BUTTON_Y, BUTTON_W, BUTTON_H, BUTTON_RADIUS, focused ? Color::Black : Color::White);
  renderer.drawRoundedRect(x, BUTTON_Y, BUTTON_W, BUTTON_H, 2, BUTTON_RADIUS, true);
  drawInk(renderer, icon, art::ICON_SIZE, art::ICON_SIZE, x + (BUTTON_W - art::ICON_SIZE) / 2,
          BUTTON_Y + 49 - art::ICON_SIZE / 2, !focused);
  fern::drawTextOnLine(renderer, UI_10_FONT_ID, x + BUTTON_W / 2, BUTTON_Y + 98, label, true, false, !focused);
}

void FernHomeActivity::render(RenderLock&&) {
  if (hasBook && !coverTried) loadCover();

  if (const auto leaf = fern::unpack(art::LEAF)) {
    renderer.writeFramebufferRegion(0, 0, SCREEN_W, SCREEN_H, leaf.get());
  } else {
    renderer.clearScreen();
  }
  drawInk(renderer, art::WORDMARK, art::WORDMARK_W, art::WORDMARK_H, fern::STATUS_LEFT,
          fern::STATUS_Y - art::WORDMARK_H / 2);
  fern::drawClock(renderer, SCREEN_W / 2, true);
  fern::drawStatusIcons(renderer);

  if (hasBook) {
    drawCover();
    const bool fits = renderer.getTextWidth(NOTOSANS_14_FONT_ID, book.title.c_str(), EpdFontFamily::BOLD) <= TEXT_W;
    const int titleFont = fits ? NOTOSANS_14_FONT_ID : NOTOSANS_12_FONT_ID;
    const std::string title = renderer.truncatedText(titleFont, book.title.c_str(), TEXT_W, EpdFontFamily::BOLD);
    fern::drawTextOnLine(renderer, titleFont, SCREEN_W / 2, TITLE_Y, title.c_str(), true, true);
    fern::drawTextOnLine(renderer, UI_10_FONT_ID, SCREEN_W / 2, DETAIL_Y, detail.c_str(), true);
    if (progress >= 0) {
      renderer.fillRoundedRect(BAR_X, BAR_Y, BAR_W, BAR_H, BAR_H / 2, Color::White);
      renderer.drawRoundedRect(BAR_X, BAR_Y, BAR_W, BAR_H, 1, BAR_H / 2, true);
      const int fill = BAR_W * progress / 100;
      if (fill >= BAR_H) renderer.fillRoundedRect(BAR_X, BAR_Y, fill, BAR_H, BAR_H / 2, Color::Black);
    }
  } else {
    fern::drawTextOnLine(renderer, NOTOSANS_14_FONT_ID, SCREEN_W / 2, TITLE_Y, tr(STR_NO_OPEN_BOOK), true, true);
    fern::drawTextOnLine(renderer, UI_10_FONT_ID, SCREEN_W / 2, DETAIL_Y, tr(STR_FERN_CHOOSE_BOOK), true);
  }

  drawButton(BOOKS, art::ICON_BOOKS, tr(STR_FERN_BOOKS));
  drawButton(APPS, art::ICON_APPS, tr(STR_FERN_APPS));
  drawButton(SETTINGS_MENU, art::ICON_SETTINGS, tr(STR_SETTINGS_TITLE));

  renderer.displayBuffer(cleanRefresh ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  cleanRefresh = false;
}
