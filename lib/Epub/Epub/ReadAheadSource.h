#pragma once

#include <ByteSource.h>

#include <algorithm>
#include <cstdint>
#include <cstring>

// Serves the small steps of decryption from larger reads that start on a card sector.
class ReadAheadSource : public freeink::content::ByteSource {
 public:
  static constexpr uint32_t CAPACITY = 16 * 1024;

  // The buffer holds CAPACITY bytes. Without one, every read goes to the source.
  ReadAheadSource(ByteSource& source, uint8_t* buffer) : source(source), buffer(buffer) {}

  int32_t readAt(uint64_t offset, void* dst, uint32_t len) override {
    if (!buffer || len > CAPACITY - SECTOR) return source.readAt(offset, dst, len);
    if (offset < start || offset + len > start + filled) {
      start = offset - offset % SECTOR;
      filled = 0;
      const int32_t got = source.readAt(start, buffer, CAPACITY);
      if (got < 0) return got;
      filled = got;
      if (offset >= start + filled) return 0;
    }
    const auto count = static_cast<uint32_t>(std::min<uint64_t>(len, start + filled - offset));
    memcpy(dst, buffer + (offset - start), count);
    return static_cast<int32_t>(count);
  }

  uint64_t size() const override { return source.size(); }

 private:
  static constexpr uint32_t SECTOR = 512;

  ByteSource& source;
  uint8_t* buffer;
  uint64_t start = 0;
  uint32_t filled = 0;
};
