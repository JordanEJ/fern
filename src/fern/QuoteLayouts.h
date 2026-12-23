#pragma once

#include <string>

class GfxRenderer;

namespace fern {

inline constexpr int QUOTE_LAYOUTS = 4;

// Draws a quote in one of four page layouts, in the largest letters that fit.
// False when it has letters the large type lacks or is too long; nothing is drawn then.
bool drawQuoteLayout(GfxRenderer& renderer, int layout, const std::string& quote, const std::string& author);

}  // namespace fern
