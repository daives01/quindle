#pragma once
#include <string_view>

#include "PuzzleVM.h"

struct PuzzleSource {
  static constexpr size_t maxFile = 512 * 1024;
  static constexpr size_t prefix = PuzzleVM::maxSource + sizeof("\r\n-- data\r\n") - 1;
  size_t code = 0, data = 0, stride = 0, count = 0, length = 0;

  bool parse(std::string_view text, size_t size) {
    if (!size || size > maxFile) return false;
    size_t marker = text.find("\n-- data\n");
    size_t windows = text.find("\n-- data\r\n");
    if (marker == text.npos && windows == text.npos) {
      code = size;
    } else {
      const bool crlf = windows < marker;
      code = crlf ? windows : marker;
      data = code + (crlf ? 10 : 9);
      if (code && text[code - 1] == '\r') --code;
    }
    return code && code <= PuzzleVM::maxSource;
  }

  bool records(std::string_view line, size_t size) {
    const auto end = line.find('\n');
    if (!end || end == line.npos) return false;
    length = end - (line[end - 1] == '\r');
    stride = end + 1;
    count = (size - data) / stride;
    return length && length <= PuzzleVM::maxRecord && count && (size - data) % stride == 0;
  }
};
