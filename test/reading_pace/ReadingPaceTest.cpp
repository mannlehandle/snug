#include <gtest/gtest.h>

#include "ReadingPace.h"

namespace {
// Reads pages of 1,000 characters at secondsPerPage, from page 0. Returns the time of the last turn.
uint32_t readPages(ReadingPace& pace, const int pages, const uint32_t secondsPerPage, uint32_t now = 1000) {
  for (int page = 0; page <= pages; ++page) {
    pace.pageShown(now, 1, page, page * 1000);
    if (page < pages) now += secondsPerPage * 1000;
  }
  return now;
}
}  // namespace

TEST(ReadingPace, UnknownUntilEnoughIsRead) {
  ReadingPace pace;
  readPages(pace, 2, 40);
  EXPECT_FALSE(pace.known());
  EXPECT_EQ(pace.minutesFor(100000), 0u);
  ReadingPace longer;
  readPages(longer, 3, 40);
  EXPECT_TRUE(longer.known());
}

TEST(ReadingPace, EstimatesFromPagesRead) {
  ReadingPace pace;
  readPages(pace, 5, 60);
  EXPECT_EQ(pace.minutesFor(12000), 12u);
  EXPECT_EQ(pace.minutesFor(1400), 1u);
  EXPECT_EQ(pace.minutesFor(400), 0u);
}

TEST(ReadingPace, IgnoresFlipsAndBreaks) {
  ReadingPace pace;
  uint32_t now = readPages(pace, 5, 60);
  const uint32_t ms = pace.milliseconds();
  pace.pageShown(now += 2000, 1, 6, 6000);    // flipped past
  pace.pageShown(now += 290000, 1, 7, 7000);  // tea: under the fixed limit, over four times the pace
  EXPECT_EQ(pace.milliseconds(), ms);
  pace.pageShown(now += 60000, 1, 8, 8000);
  EXPECT_GT(pace.milliseconds(), ms);
}

TEST(ReadingPace, OnlyTheNextPageOfTheSameChapterCounts) {
  ReadingPace pace;
  pace.pageShown(0, 1, 4, 4000);
  pace.pageShown(60000, 1, 3, 3000);   // back
  pace.pageShown(120000, 1, 9, 9000);  // jump
  pace.pageShown(180000, 2, 0, 0);     // next chapter
  pace.pageShown(240000, 2, 1, 0);     // picture page
  EXPECT_EQ(pace.characters(), 0u);
}

TEST(ReadingPace, RedrawKeepsTheTimerAndPauseDropsIt) {
  ReadingPace pace;
  pace.pageShown(0, 1, 0, 0);
  pace.pageShown(30000, 1, 0, 0);
  pace.pageShown(60000, 1, 1, 1000);
  EXPECT_EQ(pace.milliseconds(), 60000u);
  pace.pause();
  pace.pageShown(120000, 1, 2, 2000);
  EXPECT_EQ(pace.milliseconds(), 60000u);
}

TEST(ReadingPace, SurvivesTheMillisecondClockWrapping) {
  ReadingPace pace;
  pace.pageShown(UINT32_MAX - 19999, 1, 0, 0);
  pace.pageShown(40000, 1, 1, 1000);
  EXPECT_EQ(pace.milliseconds(), 60000u);
}

TEST(ReadingPace, FollowsAChangeOfPace) {
  ReadingPace pace;
  readPages(pace, 110, 60);
  EXPECT_LE(pace.characters(), 120000u);
  readPages(pace, 200, 30);
  EXPECT_NEAR(pace.minutesFor(100000), 55, 8);
}

TEST(ReadingPace, RestoreRejectsNonsense) {
  ReadingPace pace;
  pace.restore(600000, 10000);
  EXPECT_EQ(pace.minutesFor(10000), 10u);
  pace.restore(5, 10000);
  EXPECT_FALSE(pace.known());
  pace.restore(UINT32_MAX, UINT32_MAX);
  EXPECT_FALSE(pace.known());
  pace.restore(100, 0);
  EXPECT_FALSE(pace.known());
}
