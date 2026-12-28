#pragma once
#include <Memory.h>

#include <cstdint>

namespace HalMemory {
using PsramBuffer = std::unique_ptr<uint8_t[]>;
inline bool failAllocation = false;
inline PsramBuffer allocatePsram(size_t bytes) {
  return failAllocation ? nullptr : makeUniqueNoThrow<uint8_t[]>(bytes);
}
}  // namespace HalMemory
