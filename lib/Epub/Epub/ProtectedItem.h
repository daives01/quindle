#pragma once

#include <ContentProtection.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

// Reads a whole encrypted item into memory, with a null byte after it. Null on failure; free() the result.
inline uint8_t* readProtectedItem(freeink::content::ContentDecryptor& decryptor, const std::string& path, size_t* size,
                                  const std::atomic<bool>* cancelled = nullptr) {
  // Books from Libby give only the packed size. An image unpacks to a little more.
  constexpr size_t SLACK = 64 * 1024;
  const size_t expected = decryptor.decryptedSize(path);
  if (expected > SIZE_MAX / 2 - SLACK) return nullptr;
  struct Target {
    uint8_t* data;
    size_t capacity;
    size_t written;
    const std::atomic<bool>* cancelled;
  } target{nullptr, expected + expected / 2 + SLACK, 0, cancelled};
  target.data = static_cast<uint8_t*>(malloc(target.capacity + 1));
  if (!target.data) return nullptr;
  const auto append = [](void* context, const uint8_t* data, size_t count) {
    auto& to = *static_cast<Target*>(context);
    if (count > to.capacity - to.written || (to.cancelled && *to.cancelled)) return false;
    memcpy(to.data + to.written, data, count);
    to.written += count;
    return true;
  };
  if (!decryptor.decryptToSink(path, append, &target)) {
    free(target.data);
    return nullptr;
  }
  target.data[target.written] = 0;
  if (size) *size = target.written;
  auto* const fitted = static_cast<uint8_t*>(realloc(target.data, target.written + 1));
  return fitted ? fitted : target.data;
}
