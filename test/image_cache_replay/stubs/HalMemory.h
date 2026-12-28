#pragma once
#include <Memory.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>

namespace HalMemory {
struct Heap {
  size_t freeBytes;
};
inline Heap getInternalHeap() { return {1024 * 1024}; }

struct PsramDeleter {
  void operator()(uint8_t* buffer) const { free(buffer); }
};
using PsramBuffer = std::unique_ptr<uint8_t[], PsramDeleter>;
inline bool hasPsram = true;
inline PsramBuffer allocatePsram(const size_t bytes) {
  if (AllocationTest::failBytes != 0 && bytes == AllocationTest::failBytes) {
    ++AllocationTest::failures;
    return nullptr;
  }
  return PsramBuffer(hasPsram ? static_cast<uint8_t*>(malloc(bytes)) : nullptr);
}
}  // namespace HalMemory
