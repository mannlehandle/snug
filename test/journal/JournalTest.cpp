#include <ClippingStore.h>
#include <HalStorage.h>
#include <gtest/gtest.h>

#include <cstring>

#include "clippings/ClippingPreview.h"
#include "journal/HighlightIndex.h"
#include "journal/ReadingDiary.h"

namespace {
void highlight(const char* path, const char* title, const std::vector<std::string>& texts,
               const char* chapter = "One") {
  if (!fake::files.count(path)) fake::add(path);
  ClippingStore store;
  ASSERT_TRUE(store.loadForBook(path, title, "Author", "epub"));
  for (const auto& text : texts) {
    ASSERT_EQ(store.addClipping(0, 0, 0, 1, 0, 0, 1, chapter, 0, text, 1, 0, 3), ClippingStore::AddResult::Added);
  }
}

// Dates the nth highlight of the book with this title.
void setDate(const std::string& title, const size_t record, const uint32_t date) {
  for (auto& [path, node] : fake::files) {
    auto& bytes = node->bytes;
    if (!path.ends_with(".bin") || std::string(bytes.begin(), bytes.end()).find(title) == std::string::npos) continue;
    size_t at = 3;
    const auto read = [&](const size_t from, const size_t size) {
      uint32_t value = 0;
      memcpy(&value, bytes.data() + from, size);
      return value;
    };
    for (int i = 0; i < 3; ++i) at += 4 + read(at, 4);
    const size_t header = ClippingStore::recordHeaderSize(4);
    for (size_t i = 0; i < record; ++i) at += header + read(at + header - 2, 2);
    memcpy(bytes.data() + at + 16, &date, sizeof(date));
  }
}

bool load(HighlightIndex& index) {
  return index.load([] {});
}

std::string preview(const HighlightIndex& index, const size_t i) {
  char text[clippingPreview::BUFFER_BYTES];
  EXPECT_TRUE(index.readPreview(i, text, sizeof(text)));
  return text;
}

struct tm on(const int year, const int month, const int day) {
  struct tm date{};
  date.tm_year = year - 1900;
  date.tm_mon = month - 1;
  date.tm_mday = day;
  return date;
}
}  // namespace

TEST(HighlightIndex, AnEmptyCardHasNoHighlights) {
  fake::reset();
  HighlightIndex index;
  EXPECT_TRUE(load(index));
  EXPECT_EQ(index.count(), 0u);
}

TEST(HighlightIndex, PutsEveryBooksHighlightsTogetherNewestFirst) {
  fake::reset();
  highlight("/a.epub", "Emma", {"first", "second"}, "Volume One");
  highlight("/b.epub", "Dracula", {"third"}, "");
  setDate("Emma", 0, 100);
  setDate("Emma", 1, 300);
  setDate("Dracula", 0, 200);
  HighlightIndex index;
  ASSERT_TRUE(load(index));
  ASSERT_EQ(index.count(), 3u);
  EXPECT_EQ(preview(index, 0), "second");
  EXPECT_EQ(preview(index, 1), "third");
  EXPECT_EQ(preview(index, 2), "first");
  EXPECT_EQ(index.bookTitle(1), "Dracula");
  char chapter[CLIPPING_CHAPTER_TITLE_MAX];
  EXPECT_TRUE(index.readChapter(0, chapter));
  EXPECT_STREQ(chapter, "Volume One");
  EXPECT_TRUE(index.readChapter(1, chapter));
  EXPECT_STREQ(chapter, "");
  std::string text;
  EXPECT_TRUE(index.readText(2, text));
  EXPECT_EQ(text, "first");
  EXPECT_EQ(index.savedBookPath(0), "/a.epub");
}

TEST(HighlightIndex, UndatedOnesComeLast) {
  fake::reset();
  highlight("/a.epub", "Emma", {"undated", "dated"});
  setDate("Emma", 0, 0);
  setDate("Emma", 1, 5);
  HighlightIndex index;
  ASSERT_TRUE(load(index));
  ASSERT_EQ(index.count(), 2u);
  EXPECT_EQ(preview(index, 0), "dated");
}

TEST(HighlightIndex, RemovingOneAlsoTakesItFromTheBook) {
  fake::reset();
  highlight("/a.epub", "Emma", {"one", "two", "three"});
  for (int i = 0; i < 3; ++i) setDate("Emma", i, 10 + i);
  HighlightIndex index;
  ASSERT_TRUE(load(index));
  ASSERT_EQ(preview(index, 1), "two");
  ASSERT_TRUE(index.remove(1, [] {}));
  ASSERT_EQ(index.count(), 2u);
  EXPECT_EQ(preview(index, 0), "three");
  EXPECT_EQ(preview(index, 1), "one");
  EXPECT_EQ(index.savedBookPath(0), "/a.epub");
  ClippingStore store;
  ASSERT_TRUE(store.loadForBook("/a.epub", "Emma", "Author", "epub"));
  EXPECT_EQ(store.clippingCount(), 2u);
}

TEST(HighlightIndex, KnowsItsBookAfterAMove) {
  fake::reset();
  highlight("/shelf/a.epub", "Emma", {"one"});
  ASSERT_TRUE(ClippingStore::moveBook("/shelf/a.epub", "/read/a (2).epub"));
  HighlightIndex index;
  ASSERT_TRUE(load(index));
  ASSERT_EQ(index.count(), 1u);
  EXPECT_FALSE(index.isFrom(0, index.savedBookPath(0)));
  EXPECT_FALSE(index.isFrom(0, "/read/a.epub"));
  EXPECT_TRUE(index.isFrom(0, "/read/a (2).epub"));
}

TEST(HighlightIndex, NamesABookThatSyncFoundFirst) {
  fake::reset();
  highlight("/shelf/Emma - Jane Austen.epub", "", {"one"});
  {
    HighlightIndex index;
    ASSERT_TRUE(load(index));
    EXPECT_EQ(index.bookTitle(0), "Emma - Jane Austen");
  }
  {
    ClippingStore store;  // opening the book fills in its title
    ASSERT_TRUE(store.loadForBook("/shelf/Emma - Jane Austen.epub", "Emma", "Jane Austen", "epub"));
    store.unload();
  }
  HighlightIndex index;
  ASSERT_TRUE(load(index));
  ASSERT_EQ(index.count(), 1u);
  EXPECT_EQ(index.bookTitle(0), "Emma");
}

TEST(HighlightIndex, BringsBackABackup) {
  fake::reset();
  highlight("/a.epub", "Emma", {"one"});
  const std::string file = ClippingStore::filePathFor("/a.epub");
  fake::files[file + ".bak"] = fake::files[file];
  fake::files.erase(file);
  HighlightIndex index;
  ASSERT_TRUE(load(index));
  ASSERT_EQ(index.count(), 1u);
  EXPECT_TRUE(fake::files.count(file));
}

TEST(HighlightIndex, MentionsALongWait) {
  fake::reset();
  for (char c = 'a'; c < 'z'; ++c) highlight((std::string("/") + c + ".epub").c_str(), "Emma", {"one"});
  HighlightIndex index;
  int waits = 0;
  ASSERT_TRUE(index.load([&] { ++waits; }));
  EXPECT_EQ(waits, 1);
  EXPECT_EQ(index.count(), 25u);
}

TEST(HighlightIndex, ADamagedFileDoesNotHideTheOthers) {
  fake::reset();
  highlight("/a.epub", "Emma", {"one", "two"});
  fake::add(std::string(ClippingStore::DIRECTORY) + "/epub_0.bin", "rubbish");
  HighlightIndex index;
  ASSERT_TRUE(load(index));
  EXPECT_EQ(index.count(), 2u);
}

TEST(HighlightIndex, KeepsTheNewestWhenThereAreTooMany) {
  fake::reset();
  // More than one book's worth on this build: 256 in each.
  const std::vector<std::string> texts(200, "x");
  for (const char* path : {"/a.epub", "/b.epub", "/c.epub"}) highlight(path, path, texts);
  setDate("/c.epub", 7, 2);
  const uint32_t future = 4000000000u;
  setDate("/b.epub", 3, future);
  HighlightIndex index;
  ASSERT_TRUE(load(index));
  ASSERT_EQ(index.count(), HighlightIndex::MAX_HIGHLIGHTS);
  EXPECT_EQ(index.bookTitle(0), "/b.epub");
}

TEST(ReadingDiary, AddsUpEachBookOnEachDay) {
  ReadingDiary diary;
  ASSERT_TRUE(diary.begin());
  diary.add(on(2026, 12, 31), 600, "Emma", false);
  diary.add(on(2027, 1, 1), 300, "Emma", false);
  diary.add(on(2027, 1, 1), 120, "Dracula", false);
  diary.add(on(2027, 1, 1), 60, "Emma", true);
  ASSERT_EQ(diary.count(), 3u);
  EXPECT_EQ(diary.entry(0).date.key(), 20270101);
  EXPECT_EQ(diary.entry(2).date.key(), 20261231);
  const size_t emma = diary.title(0) == "Emma" ? 0 : 1;
  EXPECT_EQ(diary.entry(emma).seconds, 360u);
  EXPECT_TRUE(diary.entry(emma).finished);
  EXPECT_FALSE(diary.entry(1 - emma).finished);
  ASSERT_NE(diary.month(2027, 1), nullptr);
  EXPECT_EQ(diary.month(2027, 1)->seconds, 480u);
  EXPECT_EQ(diary.month(2027, 1)->finished, 1);
  EXPECT_EQ(diary.month(2026, 11), nullptr);
}

TEST(ReadingDiary, PutsASessionFromAWrongClockInItsPlace) {
  ReadingDiary diary;
  ASSERT_TRUE(diary.begin());
  diary.add(on(2027, 1, 3), 60, "Emma", false);
  diary.add(on(2027, 1, 1), 60, "Emma", false);
  diary.add(on(2027, 1, 2), 60, "Emma", false);
  ASSERT_EQ(diary.count(), 3u);
  for (int i = 0; i < 3; ++i) EXPECT_EQ(diary.entry(i).date.day, 3 - i);
}

TEST(ReadingDiary, LeavesOutTheOldestDaysButCountsTheirMonth) {
  ReadingDiary diary;
  ASSERT_TRUE(diary.begin());
  for (size_t i = 0; i <= ReadingDiary::MAX_ENTRIES; ++i) {
    diary.add(on(2000 + static_cast<int>(i / 336), 1 + static_cast<int>(i / 28 % 12), 1 + static_cast<int>(i % 28)), 60,
              "Emma", false);
  }
  EXPECT_EQ(diary.count(), ReadingDiary::MAX_ENTRIES);
  EXPECT_EQ(diary.entry(diary.count() - 1).date.key(), 20000102);
  EXPECT_EQ(diary.month(2000, 1)->seconds, 28u * 60);
}

TEST(ReadingDiary, ReusesThePlacesOfForgottenBooks) {
  ReadingDiary diary;
  ASSERT_TRUE(diary.begin());
  for (size_t i = 0; i < 3 * ReadingDiary::MAX_ENTRIES; ++i) {
    diary.add(on(2000 + static_cast<int>(i / 336), 1 + static_cast<int>(i / 28 % 12), 1 + static_cast<int>(i % 28)), 60,
              std::to_string(i).c_str(), false);
  }
  ASSERT_EQ(diary.count(), ReadingDiary::MAX_ENTRIES);
  for (size_t i = 0; i < diary.count(); ++i) {
    EXPECT_EQ(diary.title(i), std::to_string(3 * ReadingDiary::MAX_ENTRIES - 1 - i));
  }
}
