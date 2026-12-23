/**
 * @file tests/unit/test_stream_volume.cpp
 * @brief Umbra: reading umbraVolume / umbraAppVolumes (src/stream_volume.h).
 */
#include "../tests_common.h"

#include <src/stream_volume.h>

TEST(StreamVolumeTests, ReadsLevels) {
  const auto request = stream_volume::parse("80", "Discord.exe:30|halo, reach.exe:100");
  EXPECT_EQ(request.volume, 80);
  ASSERT_EQ(request.programs.size(), 2u);
  EXPECT_EQ(request.programs.at("discord.exe"), 30);
  EXPECT_EQ(request.programs.at("halo, reach.exe"), 100);
}

TEST(StreamVolumeTests, NothingAskedForIsEmpty) {
  EXPECT_TRUE(stream_volume::parse("", "").empty());
  EXPECT_FALSE(stream_volume::parse("0", "").empty());
  EXPECT_FALSE(stream_volume::parse("", "a.exe:0").empty());
}

TEST(StreamVolumeTests, LeavesOutWhatIsMalformed) {
  EXPECT_FALSE(stream_volume::parse("101", "").volume);
  EXPECT_FALSE(stream_volume::parse("-1", "").volume);
  EXPECT_FALSE(stream_volume::parse("50%", "").volume);
  const auto request = stream_volume::parse("", "|:40|a.exe|b.exe:|c.exe:200|d.exe:7|");
  ASSERT_EQ(request.programs.size(), 1u);
  EXPECT_EQ(request.programs.at("d.exe"), 7);
}
