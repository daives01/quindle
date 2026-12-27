#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "util/FingerTracker.h"

namespace {
using Point = FingerTracker::Point;

// Logs +x for a finger landing at x and -x for one that started at x lifting.
struct Glass {
  FingerTracker tracker;
  std::string log;

  Glass() { at(0, {}); }

  void at(const uint32_t ms, const std::vector<Point>& points) {
    tracker.update(
        points.data(), static_cast<uint8_t>(points.size()), ms,
        [this](FingerTracker::Finger& f) { log += "+" + std::to_string(f.start.x) + " "; },
        [this](FingerTracker::Finger& f) { log += "-" + std::to_string(f.start.x) + " "; });
  }
};

constexpr Point Q{33, 570};
constexpr Point W{79, 570};
constexpr Point P{447, 570};

TEST(FingerTracker, PressCountsOnLanding) {
  Glass g;
  g.at(100, {Q});
  EXPECT_EQ(g.log, "+33 ");
  g.at(110, {Q});
  g.at(180, {});
  EXPECT_EQ(g.log, "+33 -33 ");
}

TEST(FingerTracker, OverlappingThumbsBothCount) {
  Glass g;
  g.at(100, {Q});
  g.at(150, {Q, P});
  g.at(200, {P});
  g.at(250, {});
  EXPECT_EQ(g.log, "+33 +447 -33 -447 ");
}

TEST(FingerTracker, PositionsMayChangeOrder) {
  Glass g;
  g.at(100, {Q, P});
  g.at(110, {P, Q});
  g.at(120, {Q, P});
  EXPECT_EQ(g.log, "+33 +447 ");
}

TEST(FingerTracker, NextKeyWithoutAnEmptyReading) {
  Glass g;
  g.at(100, {Q});
  g.at(110, {W});
  EXPECT_EQ(g.log, "+33 -33 +79 ");
}

TEST(FingerTracker, DoubleLetterCountsTwiceButFlickerDoesNot) {
  Glass g;
  g.at(100, {Q});
  g.at(170, {});
  g.at(230, {Q});
  EXPECT_EQ(g.log, "+33 -33 +33 ");
  g.at(300, {});
  g.at(310, {Q});
  g.at(320, {});
  EXPECT_EQ(g.log, "+33 -33 +33 -33 ");
}

TEST(FingerTracker, SwipeIsOnePress) {
  Glass g;
  g.at(100, {{200, 790}});
  g.at(110, {{200, 760}});
  g.at(120, {{200, 650}});
  g.at(130, {{200, 520}});
  EXPECT_EQ(g.log, "+200 ");
  EXPECT_TRUE(g.tracker.fingers[0].moved);
}

TEST(FingerTracker, ResetIgnoresFingersAlreadyDown) {
  Glass g;
  g.tracker.reset();
  g.at(100, {Q});
  g.at(110, {Q, P});
  g.at(120, {P});
  EXPECT_EQ(g.log, "+447 ");
}
}  // namespace
