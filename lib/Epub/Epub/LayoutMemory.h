#pragma once

#include <HalMemory.h>

// Leave room for parser scratch and a contiguous inflate window.
inline bool hasLayoutHeadroom() {
  const auto internal = HalMemory::getInternalHeap();
  const auto psram = HalMemory::getPsramHeap();
  return internal.freeBytes >= 64 * 1024 && internal.largestBlockBytes >= 16 * 1024 && psram.freeBytes >= 512 * 1024 &&
         psram.largestBlockBytes >= 32 * 1024;
}
