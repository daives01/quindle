#include <gtest/gtest.h>

#include "network/TransferFiles.h"
#include "network/WifiJoin.h"

bool moveBookFile(const std::string& from, const std::string& to) { return Storage.rename(from.c_str(), to.c_str()); }
bool removeBookFile(const std::string& path) { return Storage.remove(path.c_str()); }

TEST(TransferFiles, MoveRestoresDestinationIfSourceRenameFails) {
  fake::reset();
  fake::add("/a", "first");
  fake::add("/b", "second");
  const auto before = fake::files;
  fake::failRename = 1;
  EXPECT_FALSE(transfer::moveOver("/a", "/b"));
  EXPECT_EQ(fake::files, before);
  ASSERT_TRUE(transfer::moveOver("/a", "/b"));
  EXPECT_EQ(fake::files.at("/b"), before.at("/a"));
  EXPECT_FALSE(Storage.exists("/a"));
  EXPECT_FALSE(Storage.exists("/dav-old-b"));
}

TEST(TransferFiles, CaseChangeKeepsTheSourceEvenOnFailure) {
  fake::reset();
  fake::add("/Book", "only copy");
  const auto book = fake::files.at("/Book");
  fake::failRename = 1;
  EXPECT_FALSE(transfer::moveOver("/Book", "/book"));
  EXPECT_EQ(fake::files.at("/Book"), book);
  ASSERT_TRUE(transfer::moveOver("/Book", "/book"));
  EXPECT_EQ(fake::files.at("/book"), book);
}

TEST(TransferFiles, RejectsOccupiedStagingNames) {
  fake::reset();
  fake::add("/book.davtmp", "interrupted upload");
  EXPECT_TRUE(transfer::canStage("/book"));
  EXPECT_TRUE(transfer::canStageUpload("/book"));
  fake::add("/book.part", "only copy");
  EXPECT_FALSE(transfer::canStageUpload("/book"));
  Storage.remove("/book.part");
  fake::add("/book.bak", "another book");
  EXPECT_FALSE(transfer::canStageUpload("/book"));
  EXPECT_FALSE(transfer::canStage("/book"));
}

TEST(TransferFiles, EmptyUploadChecksCloseAndLateCollisionBeforePublishing) {
  fake::reset();
  HalFile file;
  ASSERT_TRUE(Storage.openFileForWrite("", "/stage", file));
  fake::failClosePath = "/stage";
  EXPECT_FALSE(transfer::publishUpload(file, "/stage", "/book"));
  EXPECT_FALSE(Storage.exists("/stage"));
  EXPECT_FALSE(Storage.exists("/book"));
  ASSERT_TRUE(Storage.openFileForWrite("", "/stage", file));
  fake::add("/book", "existing");
  const auto book = fake::files.at("/book");
  EXPECT_FALSE(transfer::publishUpload(file, "/stage", "/book"));
  EXPECT_EQ(fake::files.at("/book"), book);
  EXPECT_FALSE(Storage.exists("/stage"));
}

TEST(WifiJoin, StaleErrorCannotExhaustFallbackAndDhcpGetsItsOwnBudget) {
  using Result = WifiJoin::Result;
  WifiJoin join{0, true};
  EXPECT_EQ(join.poll(2500, false, false, 7000), Result::RetryUnpinned);
  join = {2500, false, true};
  EXPECT_EQ(join.poll(2501, false, true, 7000), Result::Waiting);
  EXPECT_EQ(join.poll(9000, true, false, 7000), Result::Waiting);
  EXPECT_EQ(join.poll(15000, true, false, 7000), Result::Waiting);
  EXPECT_EQ(join.poll(16000, true, false, 7000), Result::TimedOut);
}
