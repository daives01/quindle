#pragma once
#include <cstdlib>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
inline int heapCapsLeft = -1;  // allocations until one fails; -1 for never
inline void* heap_caps_malloc(size_t size, int) {
  if (heapCapsLeft == 0) return nullptr;
  if (heapCapsLeft > 0) heapCapsLeft--;
  return malloc(size);
}
inline void heap_caps_free(void* p) { free(p); }
