#include <gtest/gtest.h>

#include "util/HeadlineWords.h"

namespace {
// Little words in brackets, and + where a word stays with the one before it.
std::string shown(const std::string& passage) {
  std::string out;
  for (const auto& word : headlineWords(passage)) {
    if (!out.empty()) out += ' ';
    if (word.staysWithPrevious) out += '+';
    out += word.little ? "[" + word.text + "]" : word.text;
  }
  return out;
}
}  // namespace

TEST(HeadlineWords, LittleWordsStaySmall) {
  EXPECT_EQ(shown("Believe me, my young friend, there is nothing"),
            "BELIEVE [me,] [my] YOUNG FRIEND, [there] [is] NOTHING");
  EXPECT_EQ(shown("The world is full of (the) \"and\" things."),
            "[The] WORLD [is] FULL [of] [(the)] [\"and\"] THINGS.");
  EXPECT_EQ(shown("“I was” then…"), "“I WAS” THEN…");
}

TEST(HeadlineWords, DashesNeverStartALine) {
  EXPECT_EQ(shown("nothing—absolutely nothing — half"), "NOTHING +[—] ABSOLUTELY NOTHING +[—] HALF");
  EXPECT_EQ(shown("—Who goes there?"), "[—] [Who] GOES [there?]");
}

TEST(HeadlineWords, ApostrophesAreCurly) {
  EXPECT_EQ(shown("I can't go"), "[I] CAN’T GO");
  EXPECT_EQ(shown("Them that die'll be"), "[Them] [that] DIE’LL [be]");
}

TEST(HeadlineWords, AccentsGetCapitals) {
  EXPECT_EQ(inCapitals("été à Köln, straße"), "ÉTÉ À KÖLN, STRAßE");
  EXPECT_EQ(shown("le cœur à ses raisons"), "[le] CŒUR À SES RAISONS");
}

TEST(HeadlineWords, EmptyAndOnlyLittle) {
  EXPECT_TRUE(headlineWords("").empty());
  EXPECT_TRUE(headlineWords("   ").empty());
  EXPECT_EQ(shown("There it is."), "THERE IT IS.");
}
