#include "QuoteLayouts.h"

#include <GfxRenderer.h>
#include <Utf8.h>

#include <algorithm>
#include <iterator>
#include <vector>

#include "assets/quote_type.h"
#include "fontIds.h"

namespace fern {
namespace {

constexpr int SCREEN_W = 552;
constexpr int MARGIN = 52;
constexpr int WIDTH = SCREEN_W - 2 * MARGIN;
constexpr int MARK_TOP = 60;
constexpr int NAME_BASELINE = 706;
constexpr int TEXT_BOTTOM = 648;

enum class Anchor { Middle, Bottom };

struct Layout {
  const type::Face* faces;
  const type::Mark* mark;
  bool markRight;
  bool markPale;
  bool nameRight;
  int textTop;
  Anchor anchor;
};

constexpr Layout LAYOUTS[QUOTE_LAYOUTS] = {
    {type::REGULAR, &type::MARK_A, false, false, true, 160, Anchor::Middle},
    {type::REGULAR, &type::MARK_B, false, false, false, 196, Anchor::Bottom},
    {type::BOLD, &type::MARK_C, true, false, false, 160, Anchor::Middle},
    {type::ITALIC, &type::MARK_D, false, true, true, 268, Anchor::Middle},
};

// The next letter's place in the tables; -1 at the end, -2 when it is not there.
int nextGlyph(const unsigned char** text) {
  const uint32_t code = utf8NextCodepoint(text);
  if (code == 0) return -1;
  const auto* const end = type::CHARS + type::CHAR_COUNT;
  const auto* const found = std::lower_bound(type::CHARS, end, code);
  return found != end && *found == code ? static_cast<int>(found - type::CHARS) : -2;
}

int widthOf(const type::Face& face, const std::string& text) {
  const auto* p = reinterpret_cast<const unsigned char*>(text.c_str());
  int width = 0;
  for (int g = nextGlyph(&p); g != -1; g = nextGlyph(&p)) {
    if (g >= 0) width += face.glyphs[g].advance;
  }
  return width;
}

bool covered(const std::string& text) {
  const auto* p = reinterpret_cast<const unsigned char*>(text.c_str());
  int g = nextGlyph(&p);
  while (g >= 0) g = nextGlyph(&p);
  return g == -1;
}

// Splits at spaces. False when a single word is wider than the page.
bool wrap(const type::Face& face, const std::string& text, std::vector<std::string>& lines) {
  lines.clear();
  std::string line;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find(' ', at);
    if (end == std::string::npos) end = text.size();
    const std::string word = text.substr(at, end - at);
    at = end + 1;
    if (word.empty()) continue;
    const std::string longer = line.empty() ? word : line + " " + word;
    if (widthOf(face, longer) <= WIDTH) {
      line = longer;
      continue;
    }
    if (widthOf(face, word) > WIDTH) return false;
    lines.push_back(line);
    line = word;
  }
  if (!line.empty()) lines.push_back(line);
  return !lines.empty();
}

void drawBits(const GfxRenderer& renderer, const uint8_t* bits, const int w, const int h, const int x, const int y,
              const bool pale) {
  const int rowBytes = (w + 7) / 8;
  for (int row = 0; row < h; ++row) {
    for (int col = 0; col < w; ++col) {
      if (!((bits[row * rowBytes + (col >> 3)] >> (7 - (col & 7))) & 1)) continue;
      if (pale && (((x + col) & 1) != 0 || ((y + row) & 1) != 0)) continue;
      renderer.drawPixel(x + col, y + row);
    }
  }
}

void drawLine(const GfxRenderer& renderer, const type::Face& face, const uint8_t* bits, const std::string& text, int x,
              const int baseline) {
  const auto* p = reinterpret_cast<const unsigned char*>(text.c_str());
  for (int g = nextGlyph(&p); g >= 0; g = nextGlyph(&p)) {
    const type::Glyph& glyph = face.glyphs[g];
    drawBits(renderer, bits + glyph.offset, glyph.w, glyph.h, x + glyph.left, baseline + glyph.top, false);
    x += glyph.advance;
  }
}

}  // namespace

bool drawQuoteLayout(GfxRenderer& renderer, const int layout, const std::string& quote, const std::string& author) {
  if (!covered(quote) || !covered(author)) return false;
  const Layout& page = LAYOUTS[std::clamp(layout, 0, QUOTE_LAYOUTS - 1)];

  const type::Face* face = nullptr;
  std::vector<std::string> lines;
  int step = 0;
  const int room = TEXT_BOTTOM - page.textTop;
  for (int i = type::SIZE_COUNT - 1; i >= 0; --i) {
    const type::Face& candidate = page.faces[i];
    step = candidate.size * 5 / 4;
    if (!wrap(candidate, quote, lines) || static_cast<int>(lines.size()) * step > room) continue;
    face = &candidate;
    break;
  }
  if (!face) return false;
  // Open the lines up to use what is left, but not so far that they fall apart.
  const int count = static_cast<int>(lines.size());
  step = std::min(room / count, face->size * 3 / 2);

  const type::Mark& mark = *page.mark;
  const type::Face& small = page.faces[0];
  const auto markBits = unpack(*mark.bits);
  const auto faceBits = unpack(*face->bits);
  const auto smallBits = author.empty() ? nullptr : unpack(*small.bits);
  if (!markBits || !faceBits || (!author.empty() && !smallBits)) return false;

  renderer.clearScreen();
  drawBits(renderer, markBits.get(), mark.w, mark.h, page.markRight ? SCREEN_W - MARGIN - mark.w : MARGIN, MARK_TOP,
           page.markPale);
  const int left = room - count * step;
  int baseline = page.textTop + (page.anchor == Anchor::Bottom ? left : left / 2) + (step + face->size * 7 / 10) / 2;
  for (const std::string& line : lines) {
    drawLine(renderer, *face, faceBits.get(), line, MARGIN, baseline);
    baseline += step;
  }
  if (!author.empty()) {
    const std::string name = "- " + author;
    const int width = widthOf(small, name);
    drawLine(renderer, small, smallBits.get(), name,
             page.nameRight ? std::max(MARGIN, SCREEN_W - MARGIN - width) : MARGIN, NAME_BASELINE);
  }
  return true;
}

}  // namespace fern
