#pragma once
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
inline PsramBuffer allocatePsram(const size_t bytes) { return PsramBuffer(static_cast<uint8_t*>(malloc(bytes))); }
}  // namespace HalMemory
