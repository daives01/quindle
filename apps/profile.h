#pragma once
#include <algorithm>
#include <cstdint>
#include <iostream>
extern "C" {
#include <lauxlib.h>
}

// Host test only. Preserve the VM's instruction cutoff while counting each Lua instruction.
namespace profile {
inline lua_Hook limitHook = nullptr;
inline int limit = 0, current = 0, worst = 0, calls = 0;
inline uint64_t total = 0;
inline size_t peak = 0;
inline void count(lua_State* s, lua_Debug* info) {
  ++total;
  if (++current >= limit) limitHook(s, info);
}
inline void hook(lua_State* s, lua_Hook fn, int mask, int interval) {
  if (fn) {
    limitHook = fn;
    limit = interval;
    current = 0;
    ++calls;
    lua_sethook(s, count, mask, 1);
  } else {
    worst = std::max(worst, current);
    lua_sethook(s, nullptr, 0, 0);
  }
}
inline void report(const char* name) {
  std::cout << "PROFILE " << name << " calls=" << calls << " instructions=" << total << " worst=" << worst
            << " peak=" << peak << "\n";
  total = 0;
  calls = worst = 0;
  peak = 0;
}
}  // namespace profile
#define lua_sethook profile::hook
