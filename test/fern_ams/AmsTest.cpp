#include <gtest/gtest.h>

#include <string>

#include "fern/Ams.h"

using namespace fern;

namespace {
bool put(ams::Track& t, uint8_t entity, uint8_t attribute, const std::string& v, uint32_t now = 1000) {
  return ams::apply(t, entity, attribute, reinterpret_cast<const uint8_t*>(v.data()), v.size(), now);
}
std::string shown(const std::string& v, size_t size = 64) {
  char out[64];
  ams::copyText(out, size, reinterpret_cast<const uint8_t*>(v.data()), v.size());
  return out;
}
}  // namespace

TEST(Ams, ReadsASong) {
  ams::Track t;
  EXPECT_TRUE(put(t, ams::TRACK, ams::TRACK_TITLE, "A song"));
  EXPECT_TRUE(put(t, ams::TRACK, ams::TRACK_ARTIST, "Somebody"));
  EXPECT_TRUE(put(t, ams::TRACK, ams::TRACK_DURATION, "225.500"));
  EXPECT_TRUE(put(t, ams::PLAYER, ams::PLAYER_PLAYBACK, "1,1.0,72.25"));
  EXPECT_STREQ(t.title, "A song");
  EXPECT_STREQ(t.artist, "Somebody");
  EXPECT_TRUE(t.playing);
  EXPECT_FLOAT_EQ(ams::elapsedAt(t, 1000), 72.25f);
  EXPECT_FLOAT_EQ(ams::elapsedAt(t, 11000), 82.25f);
  EXPECT_FLOAT_EQ(ams::elapsedAt(t, 999000), 225.5f);
}

TEST(Ams, PausedStandsStill) {
  ams::Track t;
  put(t, ams::PLAYER, ams::PLAYER_PLAYBACK, "0,0.0,30");
  EXPECT_FALSE(t.playing);
  EXPECT_FLOAT_EQ(ams::elapsedAt(t, 60000), 30.0f);
}

TEST(Ams, ClockWrapsAround) {
  ams::Track t;
  put(t, ams::PLAYER, ams::PLAYER_PLAYBACK, "1,1.0,10", 0xFFFFFF00u);
  EXPECT_NEAR(ams::elapsedAt(t, 0x000002E8u), 11.0f, 0.01f);
}

TEST(Ams, OddValues) {
  ams::Track t;
  for (const char* v : {"", ",", ",,", "1", "1,", "x,y,z", "1,nan,inf", "1,1.0,-5", "99999999999999999999,1e99,1e99"}) {
    EXPECT_TRUE(put(t, ams::PLAYER, ams::PLAYER_PLAYBACK, v)) << v;
    const float at = ams::elapsedAt(t, 50000);
    EXPECT_TRUE(std::isfinite(at) && at >= 0) << v;
  }
  put(t, ams::TRACK, ams::TRACK_DURATION, "-1");
  EXPECT_FLOAT_EQ(t.duration, 0);
  put(t, ams::TRACK, ams::TRACK_TITLE, "x");
  put(t, ams::TRACK, ams::TRACK_TITLE, "");
  EXPECT_STREQ(t.title, "");
  EXPECT_FALSE(put(t, ams::TRACK, 1, "Album"));
  EXPECT_FALSE(put(t, 1, 0, "3"));
}

TEST(Ams, Text) {
  EXPECT_EQ(shown("Beyonc\xC3\xA9"), "Beyonc\xC3\xA9");
  EXPECT_EQ(shown("cut \xC3"), "cut");                       // half a character at the end
  EXPECT_EQ(shown("a\xFF\x80z"), "az");                      // not UTF-8
  EXPECT_EQ(shown("hi \xF0\x9F\x8E\xB5\xEF\xB8\x8F"), "hi");  // emoji
  EXPECT_EQ(shown("one\ntwo"), "one two");
  EXPECT_EQ(shown("abc\xC3\xA9", 5), "abc");                 // no room for the whole last character
  EXPECT_EQ(shown("", 1), "");
}
