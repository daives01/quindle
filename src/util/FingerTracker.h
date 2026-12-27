#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>

// Follows each finger on its own, so a key pressed before the last one lifts still counts.
// The X4 Pro's touch controller gives positions without ids: a finger is matched to the
// nearest position in the next reading.
class FingerTracker {
 public:
  static constexpr uint8_t MAX_FINGERS = 4;

  struct Point {
    int x = 0;
    int y = 0;
  };

  struct Finger {
    Point start;
    Point now;
    uint32_t downAt = 0;
    int16_t key = 0;  // set by the caller in onDown; 0 when it hit nothing
    bool down = false;
    bool moved = false;
    bool held = false;  // the caller has acted on the hold
  };

  // onDown(finger) and onUp(finger) run once per finger, lifts first.
  template <typename OnDown, typename OnUp>
  void update(const Point* points, uint8_t count, const uint32_t nowMs, OnDown onDown, OnUp onUp) {
    if (count > MAX_FINGERS) count = MAX_FINGERS;
    std::array<bool, MAX_FINGERS> fingerDone{};
    std::array<bool, MAX_FINGERS> pointDone{};

    // Closest pairs first, so two fingers never swap.
    for (;;) {
      int bestFinger = -1;
      int bestPoint = -1;
      int bestDistance = 0;
      for (uint8_t f = 0; f < MAX_FINGERS; f++) {
        if (!fingers[f].down || fingerDone[f]) continue;
        for (uint8_t p = 0; p < count; p++) {
          if (pointDone[p]) continue;
          const int d = distance(fingers[f].now, points[p]);
          if (d > (fingers[f].moved ? SWIPE_STEP_PX : STILL_STEP_PX)) continue;
          if (bestFinger < 0 || d < bestDistance) {
            bestFinger = f;
            bestPoint = p;
            bestDistance = d;
          }
        }
      }
      if (bestFinger < 0) break;
      Finger& finger = fingers[bestFinger];
      finger.now = points[bestPoint];
      if (distance(finger.start, finger.now) > TAP_SLOP_PX) finger.moved = true;
      fingerDone[bestFinger] = true;
      pointDone[bestPoint] = true;
    }

    for (uint8_t f = 0; f < MAX_FINGERS; f++) {
      if (!fingers[f].down || fingerDone[f]) continue;
      fingers[f].down = false;
      lastLift = fingers[f].now;
      lastLiftAt = nowMs;
      lifted = true;
      if (!ignored[f]) onUp(fingers[f]);
    }

    for (uint8_t p = 0; p < count; p++) {
      if (pointDone[p]) continue;
      for (uint8_t f = 0; f < MAX_FINGERS; f++) {
        if (fingers[f].down) continue;
        fingers[f] = Finger{points[p], points[p], nowMs, 0, true, false, false};
        // A contact can flicker as it lifts. That is not a second press.
        const bool flicker = lifted && nowMs - lastLiftAt < FLICKER_MS && distance(lastLift, points[p]) <= FLICKER_PX;
        ignored[f] = ignoreNext || flicker;
        if (!ignored[f]) onDown(fingers[f]);
        break;
      }
    }
    ignoreNext = false;
  }

  // Fingers already on the glass at the next update are ignored until they lift.
  void reset() {
    fingers = {};
    ignored = {};
    lifted = false;
    ignoreNext = true;
  }

  std::array<Finger, MAX_FINGERS> fingers{};

 private:
  static constexpr int TAP_SLOP_PX = 28;
  static constexpr int STILL_STEP_PX = 40;  // under one key, so a finger landing next door is a new one
  static constexpr int SWIPE_STEP_PX = 150;
  static constexpr int FLICKER_PX = 20;
  static constexpr uint32_t FLICKER_MS = 30;

  static int distance(const Point& a, const Point& b) {
    const int dx = std::abs(a.x - b.x);
    const int dy = std::abs(a.y - b.y);
    return dx > dy ? dx : dy;
  }

  std::array<bool, MAX_FINGERS> ignored{};
  Point lastLift;
  uint32_t lastLiftAt = 0;
  bool lifted = false;
  bool ignoreNext = true;
};
