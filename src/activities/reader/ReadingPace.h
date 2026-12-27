#pragma once

#include <algorithm>
#include <cstdint>

// How fast this book is being read, from the pages turned while reading it. Jumps, flicked pages
// and a reader left lying open never count, so the time left stays believable.
class ReadingPace {
 public:
  void addPage(const uint32_t ms, const uint32_t progressBp) {
    if (ms > MAX_PAGE_MS || progressBp > MAX_PAGE_PROGRESS) return;
    readMs += ms;
    progress += progressBp;
    // Halving lets older reading fade.
    if (readMs > FADE_MS) {
      readMs /= 2;
      progress /= 2;
    }
  }

  // Minutes the given share of the book takes, at least 1. 0 = not known yet.
  int minutesFor(const int progressBp) const {
    if (progressBp <= 0 || readMs < KNOWN_MS || progress < KNOWN_PROGRESS) return 0;
    const uint64_t minutes = uint64_t{static_cast<uint32_t>(progressBp)} * readMs / progress / 60000;
    return static_cast<int>(std::clamp<uint64_t>(minutes, 1, MAX_MINUTES));
  }

  uint32_t milliseconds() const { return readMs; }
  uint32_t basisPoints() const { return progress; }
  void restore(const uint32_t ms, const uint32_t progressBp) {
    if (ms > FADE_MS || progressBp > MAX_STORED_PROGRESS) return;
    readMs = ms;
    progress = progressBp;
  }

 private:
  static constexpr uint32_t MAX_PAGE_MS = 5 * 60 * 1000;
  static constexpr uint32_t MAX_PAGE_PROGRESS = 1000;
  static constexpr uint32_t FADE_MS = 4 * 60 * 60 * 1000;
  static constexpr uint32_t KNOWN_MS = 3 * 60 * 1000;
  static constexpr uint32_t KNOWN_PROGRESS = 20;
  static constexpr uint32_t MAX_STORED_PROGRESS = 1000000;
  static constexpr uint64_t MAX_MINUTES = 99 * 60;

  uint32_t readMs = 0;
  uint32_t progress = 0;  // basis points of the book
};
