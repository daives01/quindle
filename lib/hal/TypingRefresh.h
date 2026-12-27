#pragma once

#include <BoardConfig.h>
#include <bus/EpdBus.h>

#include <cstdint>
#include <memory>

// Refreshes the X4 Pro panel in short passes, so a new letter waits for one pass and not a whole
// refresh. Each pass moves a pixel one step of STEPS towards black or white. A full change gets
// a little more drive time than a stock refresh, as ink settles back between passes, and a pixel that turns back half
// way gets back exactly what it was given, so no charge builds up.
//
// Between begin() and end() nothing else may talk to the panel.
class TypingRefresh {
 public:
  static constexpr uint8_t STEPS = 3;
  // At 50 Hz; stock drives 18 to 25 for a full change. The panel adds about 76 ms to every pass,
  // so more steps finish later.
  static constexpr uint8_t STEP_FRAMES = 9;

  // The panel must be powered and showing `frame`. False when it is not supported or memory is short.
  bool begin(const uint8_t* frame, bool inverted);
  bool active() const { return lo_ != nullptr; }
  // Starts the next pass towards `frame`, which may change once this returns. False when the panel
  // already shows it. Wait for busy() to clear before the next call.
  bool start(const uint8_t* frame);
  bool busy();
  // Hands the panel back, ready for a normal refresh to `next`.
  void end(const uint8_t* next);

 private:
  static constexpr uint16_t ROWS = 480;
  static constexpr uint16_t ROW_WORDS = 25;
  static constexpr uint16_t ROW_BYTES = ROW_WORDS * 4;
  static constexpr uint32_t WORDS = static_cast<uint32_t>(ROWS) * ROW_WORDS;
  static constexpr uint32_t BUSY_LIMIT_MS = 2000;

  struct Free {
    void operator()(uint32_t* p) const;
  };
  using Plane = std::unique_ptr<uint32_t[], Free>;

  void finishPass();
  void window(uint16_t firstByte, uint16_t lastByte);
  void upload(uint8_t command, const uint32_t* plane, const uint32_t (&changed)[ROW_WORDS]);
  void sendTables(bool last);
  void trigger(bool last);

  freeink::EpdBus bus_;
  bool busReady_ = false;
  bool uc8279_ = false;
  bool running_ = false;
  uint32_t startedAt_ = 0;
  uint32_t invert_ = 0;
  // One bit per pixel. lo_ and hi_ count its steps towards black; 1 is white in the other two.
  Plane lo_, hi_;
  Plane target_;  // the controller's "new" plane
  Plane old_;     // its "old" plane: the same as target_ where a pixel holds, the opposite where it is driven
};
