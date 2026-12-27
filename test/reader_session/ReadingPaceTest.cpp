#include <gtest/gtest.h>

#include "ReaderSession.h"
#include "ReadingPace.h"

TEST(ReadingPace, UnknownUntilEnoughIsRead) {
  ReadingPace pace;
  pace.addPage(60000, 10);
  pace.addPage(60000, 10);
  EXPECT_EQ(pace.minutesFor(100), 0);
  pace.addPage(60000, 10);
  EXPECT_EQ(pace.minutesFor(100), 10);
  EXPECT_EQ(pace.minutesFor(1), 1);
  EXPECT_EQ(pace.minutesFor(0), 0);
}

TEST(ReadingPace, IgnoresAReaderLeftOpen) {
  ReadingPace pace;
  for (int i = 0; i < 5; ++i) pace.addPage(60000, 10);
  pace.addPage(20 * 60000, 10);
  EXPECT_EQ(pace.minutesFor(100), 10);
}

TEST(ReadingPace, NewPaceReplacesOld) {
  ReadingPace pace;
  for (int i = 0; i < 240; ++i) pace.addPage(60000, 10);
  for (int i = 0; i < 480; ++i) pace.addPage(60000, 20);
  EXPECT_LE(pace.minutesFor(100), 6);
}

TEST(ReadingPace, RestoresOnlySaneValues) {
  ReadingPace pace;
  pace.restore(0xFFFFFFFF, 5);
  EXPECT_EQ(pace.milliseconds(), 0u);
  pace.restore(600000, 100);
  EXPECT_EQ(pace.minutesFor(50), 5);
}

TEST(ReadingPace, SessionReportsPagesButNotJumps) {
  ReaderSession session;
  session.onRenderComplete(0, 0, false, 1000);
  session.noteTurn(true, true);
  auto page = session.onRenderComplete(30000, 0, false, 1010);
  EXPECT_EQ(page.ms, 30000u);  // counts without a clock
  EXPECT_EQ(page.progressBp, 10u);
  page = session.onRenderComplete(60000, 0, false, 8000);
  EXPECT_EQ(page.ms, 0u);
  session.noteTurn(true, true);
  page = session.onRenderComplete(61000, 0, false, 8010);
  EXPECT_EQ(page.ms, 0u);  // flicked past
}
