#pragma once

#include <gtest/gtest.h>

#include <random>

// Mix truncation with isolated bit flips so most of each valid input survives.
template <typename Input, typename Check>
void checkMutations(const Input sample, Check check) {
  ASSERT_FALSE(sample.empty());
  std::mt19937 rng(0x584450);
  for (int i = 0; i < 128; ++i) {
    SCOPED_TRACE(i);
    auto input = sample;
    const auto offset = rng() % input.size();
    if (i % 4 == 0) {
      input.resize(offset);
    } else {
      input[offset] ^= 1u << (rng() % 8);
    }
    ASSERT_NO_FATAL_FAILURE(check(input));
  }
}
