#pragma once
#include <memory>

struct HalMemory {
  using PsramBuffer = std::unique_ptr<uint8_t[]>;
  static inline bool unavailable = false;
  struct HeapStats {
    size_t freeBytes;
  };
  static HeapStats getPsramHeap() { return {8 * 1024 * 1024}; }
  static inline size_t maxAllocation = static_cast<size_t>(-1);
  static inline int blocksLeft = -1;
  static PsramBuffer allocatePsram(size_t bytes) {
    if (bytes > maxAllocation || !blocksLeft) return nullptr;
    if (blocksLeft > 0) --blocksLeft;
    return unavailable ? nullptr : std::make_unique<uint8_t[]>(bytes);
  }
};
