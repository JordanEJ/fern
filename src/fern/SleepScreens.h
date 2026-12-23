#pragma once

class GfxRenderer;

namespace fern {

// Each draws a whole lock screen into the frame buffer without refreshing the panel.

// Hours over minutes in large pen strokes. False when the reader has no valid time.
// Uses no font and no file, so the minute-by-minute wake can draw it on its own.
bool drawSleepClock(GfxRenderer& renderer, bool withLeaf);
// A dot for every day of the year, dark once the day has passed. False without a valid date.
bool drawSleepYear(GfxRenderer& renderer);
// A random line of /quotes.txt ("quote | author"). False when there is none.
bool drawSleepQuote(GfxRenderer& renderer);
void drawPoweredOff(GfxRenderer& renderer);

}  // namespace fern
