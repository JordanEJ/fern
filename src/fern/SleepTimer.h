#pragma once

#include <ctime>

namespace fern::sleeptimer {

// Wakes the sleeping reader for a moment: every minute to redraw the clock,
// just after midnight to redraw the year, and once to power off. Kept in memory that survives deep sleep.

// Call last thing before a fresh sleep.
enum class Redraw { Never, Minute, Day };
void begin(Redraw redraw);
// True when this start is one of those moments and not a person waking the reader.
bool isWake();

// The time the screen now shows. A wake that finds nothing new to show leaves the screen alone.
void drew(const tm& local);

enum class Task { None, Redraw, PowerOff };
// What to draw now. After PowerOff nothing is scheduled any more.
Task next();
// Schedules the next moment, if any. Call right before going back to sleep.
void arm();

// Notes in /.crosspoint/sleep.log when the reader went to sleep and when a person woke it, with the
// battery level, so an overnight drain or a loss of power can be read back. Need the card.
void logSleep(unsigned batteryPercent);
void logStart(unsigned batteryPercent);

}  // namespace fern::sleeptimer
