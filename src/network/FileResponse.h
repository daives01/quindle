#pragma once

#include <HalMemory.h>
#include <HalStorage.h>
#include <WebServer.h>

#include <algorithm>

#include "util/TaskWatchdog.h"

namespace transfer {
inline void sendFile(WebServer& server, HalFile& file, const char* contentType) {
  size_t remaining = file.size();
  server.setContentLength(remaining);
  server.send(200, contentType, "");
  NetworkClient client = server.client();
  constexpr size_t blockSize = 16 * 1024;
  auto block = HalMemory::allocatePsram(blockSize);
  uint8_t fallback[512];
  auto* data = block ? block.get() : fallback;
  while (remaining) {
    // HalFile releases the card lock before the potentially slow socket writes.
    const int count = file.read(data, std::min(remaining, block ? blockSize : sizeof(fallback)));
    if (count <= 0) {
      client.stop();
      return;
    }
    size_t sent = 0;
    while (sent < static_cast<size_t>(count)) {
      resetTaskWatchdogIfSubscribed();
      const size_t n = client.write(data + sent, count - sent);
      if (!n) {
        client.stop();
        return;
      }
      sent += n;
    }
    remaining -= count;
  }
}
}  // namespace transfer
