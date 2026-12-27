#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

// Whether the comments an app starts with have the line "-- app". Other apps are games.
inline bool isMarkedAsApp(std::string_view source) {
  while (source.substr(0, 2) == "--") {
    const size_t end = source.find('\n');
    std::string_view line = source.substr(0, end);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line == "-- app") return true;
    if (end == std::string_view::npos) break;
    source.remove_prefix(end + 1);
  }
  return false;
}

// An app's icon: a square of 8 to 32 pixels, one bit each.
//
// An app may start with its icon as Lua comments, so one file is still the whole app:
//   -- icon
//   -- ..##..   one line per row, '#' is black and '.' is white
struct AppIcon {
  static constexpr int MIN_SIZE = 8;
  static constexpr int MAX_SIZE = 32;
  // The marker line, MAX_SIZE rows and "-- app", with room for Windows line ends.
  static constexpr size_t MAX_SOURCE = 9 + 8 + MAX_SIZE * (3 + MAX_SIZE + 2);

  uint32_t rows[MAX_SIZE]{};  // bit x is column x
  uint8_t size = 0;           // 0 = no icon

  // Takes a 32x32 icon from components/icons, which stores it turned by 90 degrees with 0 as black.
  void fromBitmap(const uint8_t* bitmap) {
    size = MAX_SIZE;
    for (int y = 0; y < size; ++y) {
      rows[y] = 0;
      for (int x = 0; x < size; ++x) {
        const uint8_t byte = bitmap[(size - 1 - x) * (size / 8) + y / 8];
        if (!(byte >> (7 - y % 8) & 1)) rows[y] |= uint32_t{1} << x;
      }
    }
  }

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
