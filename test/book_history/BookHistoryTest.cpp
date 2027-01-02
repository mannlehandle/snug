#include <gtest/gtest.h>

#include "util/BookHistory.h"

TEST(BookHistory, AddsUpSessions) {
  BookHistory history;
  EXPECT_TRUE(history.empty());
  history.addSession(1000, 600, 0, 800);
  history.addSession(90000, 1200, 800, 2500);
  EXPECT_EQ(history.started, 1000);
  EXPECT_EQ(history.lastRead, 91200);
  EXPECT_EQ(history.seconds, 1800u);
  EXPECT_EQ(history.furthest, 2500);
}

TEST(BookHistory, IgnoresASessionWithNoDate) {
  BookHistory history;
  history.addSession(0, 600, 0, 800);
  EXPECT_TRUE(history.empty());
}

TEST(BookHistory, ReadingAFinishedBookAgainStartsOver) {
  BookHistory history;
  history.addSession(1000, 600, 0, 10000);
  history.addSession(5000, 60, 9800, 10000);  // a look at the last pages
  EXPECT_EQ(history.started, 1000);
  history.addSession(900000, 300, 100, 400);
  EXPECT_EQ(history.started, 900000);
  EXPECT_EQ(history.seconds, 300u);
  EXPECT_EQ(history.furthest, 400);
}

TEST(BookHistory, GoingBackInAnUnfinishedBookDoesNot) {
  BookHistory history;
  history.addSession(1000, 600, 0, 6000);
  history.addSession(5000, 60, 0, 200);
  EXPECT_EQ(history.started, 1000);
  EXPECT_EQ(history.furthest, 6000);
}
