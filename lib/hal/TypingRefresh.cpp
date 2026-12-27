#include "TypingRefresh.h"

#include <Arduino.h>
#include <esp_heap_caps.h>

#include <cstring>

namespace {
constexpr uint8_t CMD_PSR = 0x00;
constexpr uint8_t CMD_PFS = 0x03;
constexpr uint8_t CMD_OLD = 0x10;
constexpr uint8_t CMD_REFRESH = 0x12;
constexpr uint8_t CMD_NEW = 0x13;
constexpr uint8_t CMD_TABLES = 0x20;  // VCOM, then white to white, black to white, white to black, black to black
constexpr uint8_t CMD_CDI = 0x50;
constexpr uint8_t CMD_WINDOW = 0x90;
constexpr uint8_t CMD_PARTIAL_IN = 0x91;
constexpr uint8_t CMD_PARTIAL_OUT = 0x92;
constexpr uint8_t CMD_CCSET = 0xE0;
constexpr uint8_t CMD_GATE_SCAN = 0xE1;
constexpr uint8_t CMD_TSSET = 0xE5;

constexpr uint8_t DRIVE_BLACK = 0x40;  // first level of a table group
constexpr uint8_t DRIVE_WHITE = 0x80;

constexpr uint16_t UC8279_FIRST_GATE = 120;
constexpr uint32_t SPI_HZ = 16000000;
}  // namespace

void TypingRefresh::Free::operator()(uint32_t* p) const { heap_caps_free(p); }

bool TypingRefresh::begin(const uint8_t* frame, const bool inverted) {
  const auto& board = BoardConfig::ACTIVE;
  uc8279_ = board.displayController == BoardConfig::DisplayController::UC8279;
  if (!frame || !BoardConfig::isX4Pro() || board.displayWidth != ROW_BYTES * 8 || board.displayHeight != ROWS ||
      (!uc8279_ && board.displayController != BoardConfig::DisplayController::UC8179)) {
    return false;
  }

  for (Plane* plane : {&lo_, &hi_, &target_, &old_}) {
    plane->reset(static_cast<uint32_t*>(heap_caps_malloc(WORDS * 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
    if (!*plane) {
      lo_.reset();
      hi_.reset();
      target_.reset();
      old_.reset();
      return false;
    }
  }

  if (!busReady_) {
    const auto& pins = board.display;
    // No reset or power pin: the panel is running and must not be disturbed.
    bus_.begin({pins.sclk, pins.mosi, pins.cs, pins.dc, -1, pins.busy},
               board.displaySpiHz ? board.displaySpiHz : SPI_HZ, freeink::BusyPolarity::UcIdleHigh);
    busReady_ = true;
  }

  running_ = false;
  invert_ = inverted ? 0xFFFFFFFFu : 0;
  memcpy(target_.get(), frame, WORDS * 4);
  for (uint32_t i = 0; i < WORDS; i++) {
    target_[i] ^= invert_;
    lo_[i] = hi_[i] = ~target_[i];
  }
  memcpy(old_.get(), target_.get(), WORDS * 4);
  uint32_t all[ROW_WORDS];
  memset(all, 0xFF, sizeof(all));
  bus_.cmd(CMD_PARTIAL_IN);
  upload(CMD_NEW, target_.get(), all);
  upload(CMD_OLD, old_.get(), all);
  window(0, ROW_BYTES - 1);
  bus_.cmd(CMD_PARTIAL_OUT);
  return true;
}

bool TypingRefresh::start(const uint8_t* frame) {
  if (!active() || !frame) return false;
  while (busy()) delay(1);

  uint32_t newChanged[ROW_WORDS] = {};
  uint32_t oldChanged[ROW_WORDS] = {};
  uint32_t driven = 0;
  uint32_t unfinished = 0;
  uint32_t i = 0;
  for (uint16_t y = 0; y < ROWS; y++) {
    for (uint16_t x = 0; x < ROW_WORDS; x++, i++) {
      uint32_t white;
      memcpy(&white, frame + i * 4, 4);
      white ^= invert_;
      const uint32_t before = target_[i];
      const uint32_t lo = lo_[i];
      const uint32_t hi = hi_[i];
      const uint32_t darken = ~white & ~(lo & hi);
      const uint32_t lighten = white & (lo | hi);
      const uint32_t drive = darken | lighten;
      const uint32_t old = white ^ drive;
      newChanged[x] |= white ^ before;
      // A refresh may copy the new plane over the old one, so the controller holds either.
      oldChanged[x] |= (old ^ old_[i]) | (old ^ before);
      if (white != before) target_[i] = white;
      if (old != old_[i]) old_[i] = old;
      if (!drive) continue;
      const uint32_t newLo = lo ^ drive;
      const uint32_t newHi = hi ^ (darken & lo) ^ (lighten & ~lo);
      lo_[i] = newLo;
      hi_[i] = newHi;
      driven |= drive;
      unfinished |= (~white & ~(newLo & newHi)) | (white & (newLo | newHi));
    }
  }

  // Once the last pass is done this levels the planes, so nothing it drove is driven again.
  bool changed = false;
  for (uint16_t x = 0; x < ROW_WORDS; x++) changed |= (newChanged[x] | oldChanged[x]) != 0;
  if (!changed) return false;

  bus_.cmd(CMD_PARTIAL_IN);
  upload(CMD_NEW, target_.get(), newChanged);
  upload(CMD_OLD, old_.get(), oldChanged);
  if (!driven) {
    window(0, ROW_BYTES - 1);
    bus_.cmd(CMD_PARTIAL_OUT);
    return false;
  }
  trigger(unfinished == 0);
  return true;
}

bool TypingRefresh::busy() {
  if (!running_) return false;
  if (bus_.isBusy() && millis() - startedAt_ < BUSY_LIMIT_MS) return true;
  finishPass();
  return false;
}

void TypingRefresh::finishPass() {
  if (!running_) return;
  running_ = false;
  bus_.cmd(CMD_PARTIAL_OUT);
}

void TypingRefresh::end(const uint8_t* next) {
  if (!active()) return;
  while (busy()) delay(1);

  // The next refresh drives a pixel only where the two planes differ. Give it what the panel shows,
  // and for a pixel part way, the opposite of what it is about to become.
  uint32_t changed[ROW_WORDS] = {};
  for (uint32_t i = 0; i < WORDS; i++) {
    uint32_t white = 0xFFFFFFFFu;
    if (next) {
      memcpy(&white, next + i * 4, 4);
      white ^= invert_;
    }
    const uint32_t shownWhite = ~(lo_[i] | hi_[i]);
    const uint32_t partWay = lo_[i] ^ hi_[i];
    const uint32_t old = shownWhite | (partWay & ~white);
    changed[i % ROW_WORDS] |= (old ^ old_[i]) | (old ^ target_[i]);
    old_[i] = old;
  }
  bus_.cmd(CMD_PARTIAL_IN);
  upload(CMD_OLD, old_.get(), changed);
  window(0, ROW_BYTES - 1);  // the UC8179 driver never sets its own
  bus_.cmd(CMD_PARTIAL_OUT);

  lo_.reset();
  hi_.reset();
  target_.reset();
  old_.reset();
}

void TypingRefresh::window(const uint16_t firstByte, const uint16_t lastByte) {
  const uint16_t left = firstByte * 8;
  const uint16_t right = lastByte * 8 + 7;
  const uint16_t top = uc8279_ ? UC8279_FIRST_GATE : 0;
  const uint16_t bottom = top + ROWS - 1;
  const uint8_t data[] = {
      static_cast<uint8_t>(left >> 8),   static_cast<uint8_t>(left),     static_cast<uint8_t>(right >> 8),
      static_cast<uint8_t>(right),       static_cast<uint8_t>(top >> 8), static_cast<uint8_t>(top),
      static_cast<uint8_t>(bottom >> 8), static_cast<uint8_t>(bottom),   0x01};
  bus_.cmd(CMD_WINDOW);
  bus_.data(data, sizeof(data));
}

// Sends the byte columns that changed, for every row. In portrait those are lines of text.
void TypingRefresh::upload(const uint8_t command, const uint32_t* plane, const uint32_t (&changed)[ROW_WORDS]) {
  const auto* bytes = reinterpret_cast<const uint8_t*>(plane);
  const auto* dirty = reinterpret_cast<const uint8_t*>(changed);
  for (uint16_t first = 0; first < ROW_BYTES; first++) {
    if (!dirty[first]) continue;
    uint16_t last = first;
    for (uint16_t x = first + 1; x < ROW_BYTES && x <= last + 2; x++) {
      if (dirty[x]) last = x;
    }
    // The datasheet wants a window at least two bytes wide.
    uint16_t from = first;
    if (last == from) last < ROW_BYTES - 1 ? last++ : from--;
    const uint16_t width = last - from + 1;

    window(from, last);
    bus_.cmd(command);
    auto transaction = bus_.beginTxn();
    uint8_t chunk[512];
    uint16_t used = 0;
    for (uint16_t row = 0; row < ROWS; row++) {
      const uint16_t y = uc8279_ ? row : ROWS - 1 - row;
      if (used + width > sizeof(chunk)) {
        transaction.writeBytes(chunk, used);
        used = 0;
      }
      memcpy(chunk + used, bytes + static_cast<uint32_t>(y) * ROW_BYTES + from, width);
      used += width;
    }
    transaction.writeBytes(chunk, used);
    first = last;
  }
}

// Only a pixel whose planes differ is driven. The last pass ends on an idle frame, as stock does.
void TypingRefresh::sendTables(const bool last) {
  static constexpr uint8_t LEVELS[] = {0, 0, DRIVE_WHITE, DRIVE_BLACK, 0};
  const uint8_t idle = last ? 1 : 0;
  for (uint8_t t = 0; t < sizeof(LEVELS); t++) {
    uint8_t table[49] = {};
    if (uc8279_) {
      const uint8_t group[] = {0x01, static_cast<uint8_t>(LEVELS[t] | STEP_FRAMES), idle, 0, 0, 0x01, 0x01};
      memcpy(table, group, sizeof(group));
    } else {
      const uint8_t group[] = {LEVELS[t], STEP_FRAMES, idle, 0, 0, 0x01};
      memcpy(table, group, sizeof(group));
    }
    bus_.cmd(CMD_TABLES + t);
    bus_.data(table, uc8279_ ? 49 : 42);
  }
}

// The stock register order for each controller, with the border left floating.
void TypingRefresh::trigger(const bool last) {
  const auto send = [this](const uint8_t command, std::initializer_list<uint8_t> data) {
    bus_.cmd(command);
    bus_.data(data.begin(), static_cast<uint16_t>(data.size()));
  };
  if (uc8279_) {
    send(CMD_CDI, {0xD7});
  } else {
    send(CMD_CDI, {0xA9, 0x07});
  }
  send(CMD_CCSET, {0x02});
  send(CMD_TSSET, {0x5A});
  if (!uc8279_) send(CMD_PSR, {0x3F, 0x48});
  send(CMD_PFS, {0x00});
  send(CMD_GATE_SCAN, {0x02});
  sendTables(last);
  window(0, ROW_BYTES - 1);
  if (uc8279_) send(CMD_PSR, {0x37, 0x48});
  bus_.cmd(CMD_REFRESH);

  running_ = true;
  startedAt_ = millis();
  while (!bus_.isBusy() && millis() - startedAt_ < 50) delay(1);
}
