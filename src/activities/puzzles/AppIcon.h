#pragma once
#include <cstddef>
#include <cstdint>

// An app's icon: a square of 8 to 32 pixels, one bit each.
//
// An app may start with its icon as Lua comments, so one file is still the whole app:
//   -- icon
//   -- ..##..   one line per row, '#' is black and '.' is white
struct AppIcon {
  static constexpr int MIN_SIZE = 8;
  static constexpr int MAX_SIZE = 32;
  // The marker line and MAX_SIZE rows, with room for Windows line ends.
  static constexpr size_t MAX_SOURCE = 9 + MAX_SIZE * (3 + MAX_SIZE + 2);

  uint32_t rows[MAX_SIZE]{};  // bit x is column x
  uint8_t size = 0;           // 0 = no icon

  // Reads the icon at the start of an app. Leaves size at 0 when it is missing or malformed.
  void parse(const char* source, const size_t length) {
    size = 0;
    size_t pos = 0;
    const char* line = nullptr;
    size_t count = 0;
    const auto next = [&] {
      if (pos >= length) return false;
      line = source + pos;
      size_t end = pos;
      while (end < length && source[end] != '\n') ++end;
      count = end - pos;
      pos = end + 1;
      if (count > 0 && line[count - 1] == '\r') --count;
      if (count < 3 || line[0] != '-' || line[1] != '-' || line[2] != ' ') return false;
      line += 3;
      count -= 3;
      return true;
    };
    if (!next() || count != 4 || line[0] != 'i' || line[1] != 'c' || line[2] != 'o' || line[3] != 'n') return;
    size_t side = 0;
    for (size_t y = 0; y == 0 || y < side; ++y) {
      if (!next()) return;
      if (y == 0) {
        if (count < MIN_SIZE || count > MAX_SIZE) return;
        side = count;
      }
      if (count != side) return;
      rows[y] = 0;
      for (size_t x = 0; x < side; ++x) {
        if (line[x] == '#') {
          rows[y] |= uint32_t{1} << x;
        } else if (line[x] != '.') {
          return;
        }
      }
    }
    size = static_cast<uint8_t>(side);
  }
};
