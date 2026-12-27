#pragma once
#include <cstddef>

struct JpegTestDisplay {
  int getDisplayWidth() const { return 800; }
  int getDisplayHeight() const { return 480; }
};
inline JpegTestDisplay display;

struct JpegTestEsp {
  size_t getFreeHeap() const { return 1 << 20; }
};
inline JpegTestEsp ESP;
