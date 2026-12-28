#pragma once

#include <cstdint>

struct WifiJoin {
  enum class Result { Waiting, RetryUnpinned, Failed, TimedOut };
  uint32_t started = 0;
  bool hinted = false;
  bool staleFailure = false;
  bool associated = false;

  Result poll(uint32_t now, bool connected, bool failed, uint32_t timeout) {
    if (connected && !associated) {
      associated = true;
      started = now;  // DHCP gets its own deadline.
    }
    // begin() may still report the previous attempt's failure until association.
    if (!failed) staleFailure = false;
    if (failed && !staleFailure) return hinted ? Result::RetryUnpinned : Result::Failed;
    if (now - started < (hinted && !associated ? 2500 : timeout)) return Result::Waiting;
    return hinted ? Result::RetryUnpinned : Result::TimedOut;
  }
};
