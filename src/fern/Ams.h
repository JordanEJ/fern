#pragma once

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

// The Apple Media Service's messages: what an iPhone says about the music it plays. Pure, so the
// tests can run it. https://developer.apple.com/library/archive/documentation/CoreBluetooth/Reference/AppleMediaService_Reference
namespace fern::ams {

inline constexpr char SERVICE[] = "89D3502B-0F36-433A-8EF4-C502AD55F8DC";
inline constexpr char REMOTE_COMMAND[] = "9B3C81D8-57B1-4A8A-B8DF-0E56F7CA51C2";
inline constexpr char ENTITY_UPDATE[] = "2F7CABCE-808D-411F-9A0C-BB92BA96C102";
inline constexpr char ENTITY_ATTRIBUTE[] = "C6B2F38C-23AB-46D8-A6AB-A3A870BBD5D7";

enum class Command : uint8_t { TogglePlayPause = 2, NextTrack = 3, PreviousTrack = 4 };

inline constexpr uint8_t PLAYER = 0;
inline constexpr uint8_t PLAYER_PLAYBACK = 1;
inline constexpr uint8_t TRACK = 2;
inline constexpr uint8_t TRACK_ARTIST = 0;
inline constexpr uint8_t TRACK_TITLE = 2;
inline constexpr uint8_t TRACK_DURATION = 3;
inline constexpr uint8_t TRUNCATED = 1;

struct Track {
  char title[160] = "";
  char artist[120] = "";
  float duration = 0;  // seconds, 0 = not known
  float elapsed = 0;   // seconds, when `atMs` was
  float rate = 0;
  uint32_t atMs = 0;
  bool playing = false;
};

// Copies text the screen can show: whole characters only, without emoji, line breaks as spaces.
inline void copyText(char* out, const size_t size, const uint8_t* text, const size_t length) {
  size_t used = 0;
  for (size_t i = 0; i < length;) {
    const uint8_t c = text[i];
    const size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (n == 0) {
      ++i;
      continue;
    }
    if (i + n > length) break;
    bool whole = true;
    for (size_t k = 1; k < n; ++k) whole = whole && (text[i + k] & 0xC0) == 0x80;
    if (!whole) {
      ++i;
      continue;
    }
    // A joiner or a variation selector only means something beside an emoji.
    const bool joiner = n == 3 && ((c == 0xE2 && text[i + 1] == 0x80 && text[i + 2] == 0x8D) ||
                                   (c == 0xEF && text[i + 1] == 0xB8 && text[i + 2] <= 0x8F));
    if (n < 4 && !joiner) {
      if (used + n >= size) break;
      if (n == 1 && c < 0x20) {
        out[used++] = ' ';
      } else {
        memcpy(out + used, text + i, n);
        used += n;
      }
    }
    i += n;
  }
  while (used > 0 && out[used - 1] == ' ') --used;
  out[used] = '\0';
}

// The number at `next`, or 0 when there is none that makes sense. `next` moves past the comma behind it.
inline float number(const char*& next) {
  char* end = nullptr;
  const float value = strtof(next, &end);
  const bool valid = end != next && std::isfinite(value) && std::fabs(value) < 1e6f;
  const char* comma = strchr(next, ',');
  next = comma ? comma + 1 : next + strlen(next);
  return valid ? value : 0;
}

// One value of an entity. False when it is none of those the reader shows.
inline bool apply(Track& track, const uint8_t entity, const uint8_t attribute, const uint8_t* value,
                  const size_t length, const uint32_t nowMs) {
  char text[48];
  const size_t n = length < sizeof(text) - 1 ? length : sizeof(text) - 1;
  if (n > 0) memcpy(text, value, n);
  text[n] = '\0';
  const char* at = text;
  if (entity == PLAYER && attribute == PLAYER_PLAYBACK) {
    // "state,rate,elapsed"; empty when no app plays.
    const int state = static_cast<int>(number(at));
    track.rate = number(at);
    const float elapsed = number(at);
    track.elapsed = elapsed > 0 ? elapsed : 0;
    track.playing = state != 0;
    track.atMs = nowMs;
    return true;
  }
  if (entity != TRACK) return false;
  switch (attribute) {
    case TRACK_ARTIST:
      copyText(track.artist, sizeof(track.artist), value, length);
      return true;
    case TRACK_TITLE:
      copyText(track.title, sizeof(track.title), value, length);
      return true;
    case TRACK_DURATION: {
      const float duration = number(at);
      track.duration = duration > 0 ? duration : 0;
      return true;
    }
    default:
      return false;
  }
}

// Seconds into the song at nowMs.
inline float elapsedAt(const Track& track, const uint32_t nowMs) {
  float at = track.elapsed;
  if (track.playing) at += static_cast<float>(nowMs - track.atMs) / 1000.0f * track.rate;
  if (at < 0) at = 0;
  return track.duration > 0 && at > track.duration ? track.duration : at;
}

}  // namespace fern::ams
