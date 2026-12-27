#include <gtest/gtest.h>

#include "activities/reader/ReturnStack.h"

namespace {
ReturnStack::Place link(const int page) { return {.page = page}; }
ReturnStack::Place jump(const int page) { return {.page = page, .jump = true}; }

void turn(ReturnStack& stack, int pages) {
  while (pages-- > 0) stack.noteTurn();
}
}  // namespace

TEST(ReturnStack, ReturnsToNewestPlaceFirst) {
  ReturnStack stack;
  stack.push(link(1));
  stack.push(link(2));
  EXPECT_EQ(stack.pop()->page, 2);
  EXPECT_EQ(stack.pop()->page, 1);
  EXPECT_FALSE(stack.pop());
}

TEST(ReturnStack, DropsOldestWhenFull) {
  ReturnStack stack;
  for (int page = 1; page <= ReturnStack::CAPACITY + 1; ++page) stack.push(link(page));
  EXPECT_EQ(stack.size(), ReturnStack::CAPACITY);
  EXPECT_EQ(stack[0].page, 2);
}

TEST(ReturnStack, RepeatedJumpsKeepWhereTheHuntBegan) {
  ReturnStack stack;
  stack.push(jump(1));
  stack.push(jump(50));
  stack.push(jump(90));
  EXPECT_EQ(stack.size(), 1);
  EXPECT_EQ(stack.pop()->page, 1);
}

TEST(ReturnStack, JumpAfterReadingSavesAgain) {
  ReturnStack stack;
  stack.push(jump(1));
  turn(stack, 1);
  stack.push(jump(50));
  EXPECT_EQ(stack.pop()->page, 50);
  EXPECT_EQ(stack.pop()->page, 1);
}

TEST(ReturnStack, SettlingForgetsJumpsButNotLinks) {
  ReturnStack stack;
  stack.push(link(1));
  stack.push(jump(2));
  turn(stack, ReturnStack::JUMP_EXPIRES_AFTER_TURNS - 1);
  EXPECT_EQ(stack.size(), 2);
  turn(stack, 1);
  ASSERT_EQ(stack.size(), 1);
  EXPECT_EQ(stack.top().page, 1);
  turn(stack, 100);
  EXPECT_EQ(stack.size(), 1);
}
