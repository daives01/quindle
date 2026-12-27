#include <cstdio>
#include <random>

#include "TypingRefresh.h"
#include "src/driver/Uc8179Driver.h"
#include "src/driver/Uc8279X4Driver.h"

using Frame = std::vector<uint8_t>;

#define CHECK(condition)                                     \
  do {                                                       \
    if (!(condition)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
      exit(1);                                               \
    }                                                        \
  } while (0)

static std::mt19937 rng(7);
static int pick(const int limit) { return static_cast<int>(rng() % limit); }

static void fill(Frame& frame, const int x0, const int y0, const int w, const int h, const bool white) {
  for (int y = y0; y < std::min(y0 + h, 480); y++) {
    for (int x = x0; x < std::min(x0 + w, 800); x++) {
      const uint8_t bit = 0x80 >> (x % 8);
      uint8_t& byte = frame[y * 100 + x / 8];
      byte = white ? byte | bit : byte & ~bit;
    }
  }
}

static bool shows(const Frame& frame, const bool inverted) {
  for (int y = 0; y < 480; y++) {
    for (int x = 0; x < 800; x++) {
      const bool white = (frame[y * 100 + x / 8] >> (7 - x % 8) & 1) != inverted;
      if (panel.at(x, y) != (white ? 0 : FakePanel::FULL_DRIVE)) return false;
    }
  }
  return true;
}

static Frame flipped(Frame frame) {
  for (uint8_t& byte : frame) byte = ~byte;
  return frame;
}

static int finish(TypingRefresh& typing, const Frame& frame) {
  int passes = 0;
  while (typing.start(frame.data())) {
    passes++;
    while (typing.busy()) {
    }
    CHECK(passes < 10);
  }
  return passes;
}

static void run(freeink::PanelDriver& driver, const bool uc8279, const bool copies, const bool inverted) {
  using freeink::RefreshMode;
  panel.reset(uc8279, copies);
  BoardConfig::ACTIVE.displayController =
      uc8279 ? BoardConfig::DisplayController::UC8279 : BoardConfig::DisplayController::UC8179;
  freeink::EpdBus bus;
  driver.begin(bus);
  // As FreeInkDisplay does, inverted output reaches the driver already flipped.
  const auto show = [&](const Frame& frame, const RefreshMode mode) {
    const Frame sent = inverted ? flipped(frame) : frame;
    driver.display(bus, sent.data(), nullptr, mode, false);
  };

  Frame frame(48000, 0xFF);
  show(frame, RefreshMode::Half);
  fill(frame, 100, 40, 300, 200, false);
  show(frame, RefreshMode::Fast);
  CHECK(shows(frame, inverted));

  TypingRefresh typing;
  for (int left = 0; left < 4; left++) {
    heapCapsLeft = left;
    CHECK(!typing.begin(frame.data(), inverted) && !typing.active());
  }
  heapCapsLeft = -1;
  CHECK(!typing.start(frame.data()));
  CHECK(typing.begin(frame.data(), inverted));
  CHECK(finish(typing, frame) == 0);

  // One letter: three passes, and little to send.
  fill(frame, 180, 60, 24, 16, true);
  panel.planeBytes = 0;
  CHECK(finish(typing, frame) == 3);
  CHECK(shows(frame, inverted));
  CHECK(panel.planeBytes <= 3 * 2 * 480 * 4);

  // The last byte column is as narrow as a change gets, and it touches the edge.
  fill(frame, 799, 5, 1, 1, false);
  fill(frame, 0, 479, 1, 1, false);
  CHECK(finish(typing, frame) == 3);
  CHECK(shows(frame, inverted));

  // A letter that joins after the first pass finishes one pass after the letter before it.
  fill(frame, 400, 300, 20, 20, false);
  CHECK(typing.start(frame.data()));
  fill(frame, 430, 300, 20, 20, false);
  CHECK(finish(typing, frame) == 3);
  CHECK(shows(frame, inverted));

  // A change of mind part way returns every frame it was given.
  const Frame before = frame;
  fill(frame, 500, 100, 40, 40, false);
  CHECK(typing.start(frame.data()));
  frame = before;
  CHECK(finish(typing, frame) == 1);
  CHECK(shows(frame, inverted));

  for (int round = 0; round < 60; round++) {
    for (int step = pick(5); step >= 0; step--) {
      fill(frame, pick(800), pick(480), 1 + pick(90), 1 + pick(90), pick(2));
      typing.start(frame.data());
    }
    if (round % 3 == 0) {
      finish(typing, frame);
      CHECK(shows(frame, inverted));
    }
    if (round % 4 == 3) {
      // Another screen interrupts, sometimes with letters part way.
      for (int n = 0; n < 6; n++) fill(frame, pick(800), pick(480), 1 + pick(200), 1 + pick(200), pick(2));
      typing.end(frame.data());
      CHECK(!typing.active());
      show(frame, RefreshMode::Fast);
      CHECK(shows(frame, inverted));
      fill(frame, pick(800), pick(480), 100, 100, pick(2));
      show(frame, RefreshMode::Fast);
      CHECK(shows(frame, inverted));
      CHECK(typing.begin(frame.data(), inverted));
    }
  }
  CHECK(!panel.overdriven);
}

int main() {
  // What a real controller copies after a refresh is not certain, so neither may matter.
  for (const bool copies : {false, true}) {
    for (const bool inverted : {false, true}) {
      run(freeink::uc8179Driver(), false, copies, inverted);
      run(freeink::uc8279X4Driver(), true, copies, inverted);
    }
  }
  BoardConfig::ACTIVE.displayController = BoardConfig::DisplayController::SSD1677;
  const Frame frame(48000, 0xFF);
  CHECK(!TypingRefresh().begin(frame.data(), false));
  puts("typing refresh passed");
}
