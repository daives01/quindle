#include <gtest/gtest.h>

#include "stats/ReadingStats.h"

using stats::ReadingStats;
using stats::Session;

namespace {
constexpr int64_t TODAY = 20000;

Session at(const int64_t day, const uint32_t seconds, const uint16_t from = 0, const uint16_t to = 0,
           const char* path = "/a.epub") {
  return {day * 86400 + 12 * 3600, 0, seconds, from, to, path, path + 1};
}
}  // namespace

TEST(ReadingStats, AddsUpTheWeek) {
  ReadingStats stats(TODAY);
  stats.add(at(TODAY - 7, 100), false);
  stats.add(at(TODAY - 6, 200), false);
  stats.add(at(TODAY, 300), false);
  stats.add(at(TODAY, 60), true);
  stats.add(at(TODAY + 1, 1000), false);
  EXPECT_EQ(stats.secondsToday(), 360u);
  EXPECT_EQ(stats.secondsThisWeek(), 560u);
  EXPECT_EQ(stats.days().front(), 200u);
}

TEST(ReadingStats, UsesTheLocalDay) {
  ReadingStats stats(TODAY);
  Session late = at(TODAY, 100);
  late.start = (TODAY + 1) * 86400 + 3600;  // 01:00 UTC tomorrow
  late.zoneMinutes = -300;
  stats.add(late, false);
  EXPECT_EQ(stats.secondsToday(), 100u);
}

TEST(ReadingStats, SplitsReadingAtLocalMidnight) {
  ReadingStats stats(TODAY);
  Session late = at(TODAY, 150);
  late.zoneMinutes = -420;
  late.start = TODAY * 86400 + 7 * 3600 - 90;
  stats.add(late, true);
  EXPECT_EQ(stats.secondsToday(), 60u);
  EXPECT_EQ(stats.secondsThisWeek(), 150u);
  EXPECT_EQ(stats.streak(), 2);
}

TEST(ReadingStats, CountsTheStreak) {
  ReadingStats stats(TODAY);
  EXPECT_EQ(stats.streak(), 0);
  stats.add(at(TODAY - 5, 100), false);
  stats.add(at(TODAY - 3, 100), false);
  stats.add(at(TODAY - 2, 30), false);
  stats.add(at(TODAY - 2, 30), false);
  stats.add(at(TODAY - 1, 100), false);
  EXPECT_EQ(stats.streak(), 3);  // nothing read yet today
  stats.add(at(TODAY, 59), false);
  EXPECT_EQ(stats.streak(), 3);
  stats.add(at(TODAY, 1), false);
  EXPECT_EQ(stats.streak(), 4);
  stats.add(at(TODAY, 100), false);
  EXPECT_EQ(stats.streak(), 4);
}

TEST(ReadingStats, EndsTheStreak) {
  ReadingStats stats(TODAY);
  stats.add(at(TODAY - 2, 100), false);
  EXPECT_EQ(stats.streak(), 0);
}

TEST(ReadingStats, CountsAFinishedBookOnce) {
  ReadingStats stats(TODAY);
  stats.add(at(TODAY - 2, 600, 9000, 9950), false);
  stats.add(at(TODAY - 1, 600, 9950, 10000), false);
  stats.add(at(TODAY, 600, 0, 10000, "/news.epub"), true);
  EXPECT_EQ(stats.finishedCount(), 1u);
  EXPECT_EQ(stats.secondsLeft(), 0u);
}

TEST(ReadingStats, EstimatesTheTimeLeft) {
  ReadingStats stats(TODAY);
  stats.add(at(TODAY - 1, 600, 0, 500), false);
  EXPECT_EQ(stats.secondsLeft(), 9500u * 600 / 500);
  stats.add(at(TODAY, 20, 500, 5000), false);  // skipped ahead
  EXPECT_EQ(stats.secondsLeft(), 5000u * 600 / 500);
  stats.add(at(TODAY, 100, 0, 50, "/b.epub"), false);
  EXPECT_EQ(stats.currentTitle(), "b.epub");
  EXPECT_EQ(stats.secondsLeft(), 0u);
  stats.add(at(TODAY, 60, 5000, 5050), false);
  EXPECT_EQ(stats.currentPath(), "/a.epub");
  EXPECT_EQ(stats.secondsLeft(), 4950u * 660 / 550);
}

TEST(ReadingStats, OversizedHistoryStillCountsTimeAndKeepsKnownPace) {
  ReadingStats stats(TODAY);
  stats.add(at(TODAY, 600, 0, 500), false);
  for (int i = 0; i < 10000; ++i) {
    const auto path = "/" + std::string(512, 'x') + std::to_string(i);
    stats.add(at(TODAY, 1, 9900, 10000, path.c_str()), false);
  }
  EXPECT_TRUE(stats.limited());
  EXPECT_LT(stats.finishedCount(), 10000u);
  EXPECT_EQ(stats.secondsToday(), 10600u);
  stats.add(at(TODAY, 60, 500, 550), false);
  EXPECT_EQ(stats.secondsLeft(), 9450u * 660 / 550);
}
