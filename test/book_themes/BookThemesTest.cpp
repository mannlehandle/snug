#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "BookThemes.h"

namespace {
themes::BookTerms collect(const std::vector<std::string>& subjects, const std::string& blurb = "",
                          size_t piece = 1000) {
  themes::Collector collector;
  for (const auto& subject : subjects) {
    for (size_t i = 0; i < subject.size(); i += piece) {
      const auto part = subject.substr(i, piece);
      collector.subjectText(part.data(), part.size());
    }
    collector.endSubject();
  }
  for (size_t i = 0; i < blurb.size(); i += piece) {
    const auto part = blurb.substr(i, piece);
    collector.blurbText(part.data(), part.size());
  }
  collector.endBlurb();
  return collector.finish();
}

// The one term a subject or a blurb gives.
uint16_t only(const themes::BookTerms& book) {
  EXPECT_EQ(book.count(), 1u);
  return book.terms[0];
}
}  // namespace

TEST(BookThemes, KeepsTheBlurbAsItArrivesUpToALimit) {
  themes::Collector collector;
  std::string kept;
  collector.keepBlurb(kept);
  const std::string first = "<p>A mole goes ";
  const std::string second = "boating.</p>";
  collector.blurbText(first.data(), first.size());
  collector.blurbText(second.data(), second.size());
  EXPECT_EQ(kept, first + second);
  const std::string tooLong(8000, 'x');
  collector.blurbText(tooLong.data(), tooLong.size());
  collector.blurbText(first.data(), first.size());
  EXPECT_EQ(kept, first + second);
}

TEST(BookThemes, OneGenreHasOneTermHoweverItIsSpelt) {
  const uint16_t thriller = only(collect({"Thriller"}));
  EXPECT_EQ(only(collect({"Thrillers"})), thriller);
  EXPECT_EQ(only(collect({"  THRILLERS. "})), thriller);
  EXPECT_EQ(only(collect({"Thriller Fiction"})), thriller);
  EXPECT_EQ(only(collect({"Sci-Fi"})), only(collect({"Science Fiction"})));
  EXPECT_EQ(only(collect({"Spy"})), only(collect({}, "A spy story.")));
  EXPECT_NE(only(collect({"Science Fiction"})), thriller);
}

TEST(BookThemes, SplitsCombinedSubjects) {
  const auto book = collect({"Fiction / Mystery & Detective - General", "Crime and Suspense; Espionage"});
  EXPECT_EQ(book.tagCount, 5);
  for (const char* tag : {"Mystery", "Detective", "Crime", "Suspense", "Espionage"}) {
    EXPECT_EQ(book.weight(only(collect({tag}))), 1.0f) << tag;
  }
}

// Publishers, Project Gutenberg and libraries each write subjects their own way.
TEST(BookThemes, ReadsOtherCataloguesSubjects) {
  const auto has = [](const themes::BookTerms& book, const char* tag) {
    return book.weight(only(collect({tag}))) == 1;
  };
  EXPECT_TRUE(has(collect({"FICTION / Romance / Historical / Regency"}), "Regency"));
  EXPECT_TRUE(has(collect({"Detective and mystery stories"}), "Mystery"));
  EXPECT_TRUE(has(collect({"Detective and mystery stories"}), "Detective"));
  EXPECT_TRUE(has(collect({"England -- Social life and customs -- 19th century -- Fiction"}), "Social life"));
  EXPECT_TRUE(has(collect({"Ghost stories, English"}), "Supernatural"));
  EXPECT_TRUE(has(collect({"Love stories"}), "Romance"));
  EXPECT_TRUE(has(collect({"Epic Fantasy"}), "Fantasy"));
  EXPECT_TRUE(has(collect({"Cozy Mysteries"}), "Mystery"));
  EXPECT_TRUE(has(collect({"Historical Science Fiction"}), "Science Fiction"));
  EXPECT_TRUE(has(collect({"Mysteries & Thrillers"}), "Mystery"));
  EXPECT_TRUE(has(collect({"Biographies & Memoirs"}), "Biography"));
  EXPECT_TRUE(has(collect({"Children's stories"}), "Juvenile Fiction"));
  EXPECT_TRUE(has(collect({"Children’s Books"}), "Childrens Books"));
  EXPECT_TRUE(has(collect({"Krimi", "Spannung"}), "Krimi"));
}

TEST(BookThemes, IgnoresVagueTagsAndPublicity) {
  EXPECT_EQ(collect({"Fiction", "General", "Adult", ""}, "An exquisite edition with stunning features.").count(), 0u);
}

TEST(BookThemes, BlurbSkipsMarkupAndCountsLess) {
  const auto book = collect({"Crime"}, "<p class=\"vampire\">A <b>murder</b> at the castle. Murder!</p> A crime.");
  EXPECT_EQ(book.tagCount, 1);
  EXPECT_EQ(book.blurbCount, 2);  // murder, medieval; crime is already a tag
  EXPECT_EQ(book.weight(only(collect({}, "murderer"))), 0.5f);
  EXPECT_EQ(book.weight(only(collect({"Vampires"}))), 0.0f);
}

TEST(BookThemes, PieceSizeDoesNotMatter) {
  const std::vector<std::string> subjects{"Mystery & Detective - Police Procedural", "War and Military"};
  const std::string blurb = "<i>Ghosts</i>, a king's war & an extraterrestrialsabcdefgh alien";
  const auto whole = collect(subjects, blurb);
  for (const size_t piece : {1, 2, 3, 7}) {
    const auto parts = collect(subjects, blurb, piece);
    EXPECT_EQ(memcmp(&parts, &whole, sizeof(whole)), 0) << piece;
  }
}

TEST(BookThemes, StaysWithinItsRecord) {
  std::vector<std::string> subjects;
  for (int i = 0; i < 60; ++i) subjects.push_back("genre" + std::to_string(i));
  subjects.push_back(std::string(5000, 'x'));
  const auto book = collect(subjects,
                            "spy murder crime ghost vampire horror castle king war planet alien hacker magic ocean "
                            "forest romance college " +
                                std::string(5000, 'y'));
  EXPECT_EQ(book.tagCount, themes::MAX_TAGS);
  EXPECT_EQ(book.blurbCount, themes::MAX_BLURB);
  EXPECT_TRUE(book.valid());
}

TEST(BookThemes, CloserBooksScoreHigher) {
  const auto spies = collect({"Espionage", "Thriller", "Mystery"});
  const auto alsoSpies = collect({"Thrillers", "Espionage"}, "A murder mystery");
  const auto cosy = collect({"Mystery", "Cozy"});
  const auto romance = collect({"Romance", "Classics"});
  themes::Matcher matcher(spies);
  for (const auto& book : {spies, alsoSpies, cosy, cosy, romance, romance}) matcher.addToLibrary(book);
  matcher.finishLibrary();
  EXPECT_GT(matcher.score(alsoSpies), matcher.score(cosy));
  EXPECT_GT(matcher.score(cosy), 0.0f);
  EXPECT_EQ(matcher.score(romance), 0.0f);
  EXPECT_EQ(matcher.score(themes::BookTerms{}), 0.0f);
}

TEST(BookThemes, BookWithNothingToGoOnMatchesNothing) {
  themes::Matcher matcher{themes::BookTerms{}};
  matcher.addToLibrary(collect({"Crime"}));
  matcher.finishLibrary();
  EXPECT_EQ(matcher.score(collect({"Crime"})), 0.0f);
}
