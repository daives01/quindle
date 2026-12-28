#pragma once

#include <HalMemory.h>
#include <HalStorage.h>

#include <algorithm>
#include <cstring>

class TransferBuffer {
 public:
  bool write(HalFile& file, const uint8_t* data, size_t length) {
    if (!started) {
      buffer = HalMemory::allocatePsram(CAPACITY);
      started = true;
    }
    while (length) {
      if (!buffer || (!used && length >= CAPACITY)) return file.write(data, length) == length;
      const size_t n = std::min(length, CAPACITY - used);
      memcpy(buffer.get() + used, data, n);
      used += n;
      data += n;
      length -= n;
      if (used == CAPACITY && !flush(file)) return false;
    }
    return true;
  }

  bool flush(HalFile& file) {
    const size_t n = used;
    used = 0;
    return !n || file.write(buffer.get(), n) == n;
  }

  bool close(HalFile& file) {
    const bool ok = flush(file);
    return file.close() && ok;
  }

 private:
  static constexpr size_t CAPACITY = 16 * 1024;
  HalMemory::PsramBuffer buffer;
  size_t used = 0;
  bool started = false;
};
