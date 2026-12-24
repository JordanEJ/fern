#pragma once

#include <cstdint>

// When Bluetooth may be on, and for what. One use at a time: an iPhone's music (fern/Phone.h) or a page
// turner (lib/BlePageTurner). Both bring up the same radio, so the one stops before the other starts.
// Main loop only, unless noted.
namespace fern::bluetooth {

enum class Use : uint8_t { None = 0, Music = 1, Remote = 2 };  // saved: append only

bool available();
Use use();
// Switched on, with something to do.
bool isOn();
void setOn(bool on);
// Chooses what Bluetooth is for, and switches it on. Use::None switches it off, and nothing starts it by
// itself again.
void setUse(Use use);
// The pairing page is open: a new iPhone may connect.
void setPairing(bool open);
void forgetPhone();
// Someone looks at the music: try again if the reader had given up waiting for the iPhone.
void nudge();
// Once per pass, after bleturner::tick. mayStart: the screen in front has been drawn.
void tick(bool storageBusy, bool mayStart);
// Stops the iPhone's link, waiting up to timeoutMs.
bool beforeSleep(uint32_t timeoutMs);
// An iPhone or a remote is connected. Any task.
bool connected();

}  // namespace fern::bluetooth
