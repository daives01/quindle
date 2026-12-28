#pragma once
// A UC8179 or UC8279 with its glass, driven through the calls the panel drivers make.
#include <Arduino.h>

#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>

struct FakePanel {
  static constexpr int GATES = 600;
  static constexpr int WIDTH_BYTES = 100;
  static constexpr int FULL_DRIVE = 27;  // frames from white to black

  bool uc8279 = false;
  bool copiesNewToOld = false;
  std::vector<uint8_t> oldPlane, newPlane;
  std::vector<int> ink;  // frames of black drive in each pixel
  uint8_t registers[256][64] = {};
  bool partial = false;
  int busyPolls = 0;
  int refreshes = 0;
  size_t planeBytes = 0;
  bool overdriven = false;
  // Instead of moving ink, note everything each refresh depends on.
  bool recordsOnly = false;
  std::vector<std::vector<uint8_t>> seen;

  uint8_t command = 0;
  size_t position = 0;

  void reset(const bool isUc8279, const bool copies, const bool recordOnly = false) {
    *this = FakePanel{};
    uc8279 = isUc8279;
    copiesNewToOld = copies;
    oldPlane.assign(GATES * WIDTH_BYTES, 0x5A);
    newPlane.assign(GATES * WIDTH_BYTES, 0xA5);
    recordsOnly = recordOnly;
    if (!recordsOnly) ink.assign(GATES * WIDTH_BYTES * 8, 9);
    const uint8_t whole[] = {0, 0, 0x03, 0x1F, 0, 0, 0x02, 0x57, 1};
    memcpy(registers[0x90], whole, sizeof(whole));
  }

  int windowAt(const int i) const { return registers[0x90][i] << 8 | registers[0x90][i + 1]; }

  void send(const uint8_t c) {
    assert(busyPolls == 0);
    command = c;
    position = 0;
    if (c == 0x91) partial = true;
    if (c == 0x92) partial = false;
    if (c == 0x12) refresh();
  }

  void data(const uint8_t* bytes, const size_t count) {
    assert(busyPolls == 0);
    if (command != 0x10 && command != 0x13) {
      for (size_t i = 0; i < count; i++) {
        if (position < 64) registers[command][position++] = bytes[i];
      }
      return;
    }
    planeBytes += count;
    const int left = partial ? windowAt(0) / 8 : 0;
    const int right = partial ? windowAt(2) / 8 : WIDTH_BYTES - 1;
    const int top = partial ? windowAt(4) : 0;
    const int bottom = partial ? windowAt(6) : GATES - 1;
    assert(right > left && right < WIDTH_BYTES && top <= bottom && bottom < GATES);
    const int width = right - left + 1;
    auto& plane = command == 0x10 ? oldPlane : newPlane;
    if (width == WIDTH_BYTES) {
      assert(position + count <= static_cast<size_t>(bottom - top + 1) * WIDTH_BYTES);
      memcpy(plane.data() + top * WIDTH_BYTES + position, bytes, count);
      position += count;
      return;
    }
    for (size_t i = 0; i < count; i++, position++) {
      const int gate = top + static_cast<int>(position) / width;
      assert(gate <= bottom);
      plane[gate * WIDTH_BYTES + left + position % width] = bytes[i];
    }
  }

  // Frames towards black for one table, and how long it runs.
  void table(const int index, int& black, int& frames) const {
    const uint8_t* t = registers[0x20 + index];
    black = frames = 0;
    for (int group = 0; group < 7; group++) {
      const uint8_t* g = t + group * (uc8279 ? 7 : 6);
      int groupFrames = 0;
      int groupBlack = 0;
      for (int phase = 0; phase < 4; phase++) {
        const int level = uc8279 ? g[1 + phase] >> 6 : g[0] >> (6 - phase * 2) & 3;
        const int length = uc8279 ? g[1 + phase] & 0x3F : g[1 + phase];
        groupFrames += length;
        groupBlack += level == 1 ? length : level == 2 ? -length : 0;
      }
      const int repeats = uc8279 ? g[6] : g[5];
      if (repeats == 0 || groupFrames == 0) break;
      frames += groupFrames * repeats;
      black += groupBlack * repeats;
    }
  }

  void refresh() {
    refreshes++;
    busyPolls = 3;
    if (recordsOnly) return record();
    const bool ownTables = registers[0x00][0] & 0x20;
    int black[5], frames[5];
    for (int t = 0; t < 5; t++) {
      table(t, black[t], frames[t]);
      if (ownTables) assert(frames[t] == frames[0]);
    }
    if (partial) assert(windowAt(0) == 0 && windowAt(2) == 799);
    const int top = uc8279 ? 120 : 0;
    for (int gate = top; gate < top + 480; gate++) {
      for (int x = 0; x < 800; x++) {
        const int byte = gate * WIDTH_BYTES + x / 8;
        const bool wasWhite = oldPlane[byte] >> (7 - x % 8) & 1;
        const bool white = newPlane[byte] >> (7 - x % 8) & 1;
        int& pixel = ink[gate * 800 + x];
        if (!partial) {
          pixel = white ? 0 : FULL_DRIVE;  // a flashing refresh sets every pixel
        } else if (!ownTables) {
          if (white != wasWhite) pixel = white ? 0 : FULL_DRIVE;
        } else {
          pixel += black[wasWhite ? (white ? 1 : 3) : (white ? 2 : 4)];
          if (pixel < 0 || pixel > FULL_DRIVE) overdriven = true;
        }
      }
    }
    if (copiesNewToOld) oldPlane = newPlane;
  }

  void record() {
    auto& bytes = seen.emplace_back();
    bytes.reserve(oldPlane.size() + newPlane.size() + 1024);
    const auto append = [&](const uint8_t* p, const size_t n) { bytes.insert(bytes.end(), p, p + n); };
    append(oldPlane.data(), oldPlane.size());
    append(newPlane.data(), newPlane.size());
    for (const int c : {0x00, 0x01, 0x03, 0x20, 0x21, 0x22, 0x23, 0x24, 0x2A, 0x30, 0x50, 0x82, 0xE0, 0xE1, 0xE5}) {
      append(registers[c], sizeof(registers[c]));
    }
    if (partial) append(registers[0x90], 9);
    bytes.push_back(partial);
    if (copiesNewToOld) oldPlane = newPlane;
  }

  // Ink at a framebuffer position.
  int at(const int x, const int y) const { return ink[(uc8279 ? 120 + y : 479 - y) * 800 + x]; }
};

inline FakePanel panel;

namespace freeink {
enum class BusyPolarity { ActiveHigh, ActiveLow, X3TwoPhase, UcIdleHigh, ActiveLowReady };
struct EpdPins {
  int8_t sclk, mosi, cs, dc, rst, busy, powerEnable = -1;
};
class EpdBus {
 public:
  class Transaction {
   public:
    void writeBytes(const uint8_t* p, const uint16_t n) { panel.data(p, n); }
    void data(const uint8_t d) { panel.data(&d, 1); }
  };
  void begin(const EpdPins&, uint32_t, BusyPolarity, int8_t = -1, int8_t = -1) {}
  void cmd(const uint8_t c) { panel.send(c); }
  void data(const uint8_t d) { panel.data(&d, 1); }
  void data(const uint8_t* p, const uint16_t n) { panel.data(p, n); }
  void cmdData2(const uint8_t c, const uint8_t a, const uint8_t b) {
    cmd(c);
    data(a);
    data(b);
  }
  void cmdData(const uint8_t c, const uint8_t* p, const uint16_t n) {
    cmd(c);
    data(p, n);
  }
  Transaction beginTxn() { return {}; }
  void fillPlane(const uint8_t c, const uint8_t value, const uint16_t rows, const uint16_t width) {
    cmd(c);
    const std::vector<uint8_t> bytes(static_cast<size_t>(rows) * width, value);
    panel.data(bytes.data(), bytes.size());
  }
  void reset(uint16_t = 0) {}
  void waitBusy(const char* = nullptr) { panel.busyPolls = 0; }
  void waitRefreshComplete(const char* = nullptr) { panel.busyPolls = 0; }
  bool isBusy() const { return panel.busyPolls > 0 && --panel.busyPolls > 0; }
  EpdPins pins() const { return {}; }
  void setBusyWaitHooks(void (*)(), void (*)()) {}
  void setBusyWaitSliceHook(bool (*)(int8_t, uint8_t)) {}
};
}  // namespace freeink
