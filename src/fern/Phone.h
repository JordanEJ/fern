#pragma once

#include <cstdint>

#include "fern/Ams.h"

// The Bluetooth link to an iPhone. The reader offers itself, the phone connects, and the reader then
// asks the phone's media service what plays. A task of its own runs the radio; everything here is
// called on the main loop unless it says otherwise. fern/Bluetooth.h decides when the link may be up.
namespace fern::phone {

enum class State : uint8_t {
  Off,
  Starting,
  Waiting,     // offering itself; no phone connected
  Connecting,  // a phone is there: pairing, or asking for its music
  Connected,
  Failed,      // the radio did not start
};

// What the phone calls this reader: the OS and the last five digits of the number on the Device page.
const char* readerName();
// False in builds without a Bluetooth radio.
bool compiledIn();
// Starts the link. knownPhone: the paired phone's address; empty accepts a new one, as does `pairing`.
bool start(const char* knownPhone, bool pairing);
// Lets a new phone pair, or no longer does.
void setPairing(bool on);
// Asks the link to stop; running() tells when it has.
void requestStop();
// Stops it, waiting up to timeoutMs. False: still stopping.
bool stop(uint32_t timeoutMs);
bool running();
// Any task.
State state();
// Goes up with every change of the state or the music. Any task.
uint32_t revision();
// Any task.
ams::Track track();
void send(ams::Command command);
// How long no phone has been connected, in milliseconds.
uint32_t waitingMs();
// A phone paired since the last call: its address and name.
bool takePaired(char (&address)[18], char (&name)[32]);
// Drops the connected phone and its pairing.
void forget();

}  // namespace fern::phone
