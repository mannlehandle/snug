#include "util/NextReads.h"

#include <HalStorage.h>
#include <LibraryBuilder.h>
#include <LibraryText.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <iterator>

#include "ReadingListStore.h"
#include "util/BookProgress.h"
#include "util/BookThemeIndex.h"

namespace {
constexpr int FINISHED = 100;
constexpr int MAX_SAME_AUTHOR = 2;
// Each check opens files in the book's cache, so a shelf of read books must not stall Home.
constexpr int MAX_PROGRESS_CHECKS = 40;

// Next to these, two books with the same genres score about 1000.
constexpr uint16_t SAME_AUTHOR_SCORE = 500;
constexpr uint16_t SAME_FOLDER_SCORE = 250;  // less for a folder that holds much of the library

struct Candidate {
  uint32_t fileSize;
  uint16_t ordinal;
  uint16_t score;
  bool sameAuthor;
  bool sameFolder;
};

// Adds what each candidate shares in genre and theme with the current book.
// Candidates are left sorted by file size.
void scoreThemes(Candidate* candidates, const size_t count, const uint32_t currentSize) {
  themes::BookTerms current;
  book_themes::forEach([&](const themes::BookTerms& book) {
    if (book.fileSize != currentSize) return true;
    current = book;
    return false;
  });
  if (current.count() == 0) return;

  std::sort(candidates, candidates + count,
            [](const Candidate& a, const Candidate& b) { return a.fileSize < b.fileSize; });
  const auto find = [&](const uint32_t size) {
    return std::lower_bound(candidates, candidates + count, size, [](const Candidate& candidate, const uint32_t value) {
      return candidate.fileSize < value;
    });
  };
  themes::Matcher matcher(current);
  book_themes::forEach([&](const themes::BookTerms& book) {
    const Candidate* found = find(book.fileSize);  // books no longer on the card do not count
    if (found != candidates + count && found->fileSize == book.fileSize) matcher.addToLibrary(book);
    return true;
  });
  matcher.finishLibrary();
  book_themes::forEach([&](const themes::BookTerms& book) {
    const auto score = static_cast<uint16_t>(matcher.score(book) * 1000.0f);
    if (score == 0) return true;
    for (Candidate* it = find(book.fileSize); it != candidates + count && it->fileSize == book.fileSize; ++it) {
      it->score += score;
    }
    return true;
  });
}

struct Picks {
  std::string current;
  size_t wanted = 0;
  uint32_t librarySize = 0;  // the index they came from
  uint32_t themeRevision = 0;
  std::vector<RecentBook> books;
};
Picks lastPicks;

bool listed(const std::vector<RecentBook>& books, const std::string& path) {
  return std::any_of(books.begin(), books.end(), [&](const RecentBook& book) { return book.path == path; });
}

bool isUnread(const RecentBook& book) { return !RecentBooksStore::isMissing(book) && loadBookProgress(book.path) < 0; }

std::vector<RecentBook> pickSuggestions(const std::vector<RecentBook>& shown, const size_t wanted,
                                        library::LibraryIndexFile& index, library::ClixRecord& record) {
  std::vector<RecentBook> picks;
  const std::string& current = shown.front().path;
  library::BookIdentity identity{library::clixPathHash(current.data(), current.size()), 0};
  {
    HalFile file;
    if (Storage.openFileForRead("NEXT", current.c_str(), file)) identity.fileSize = static_cast<uint32_t>(file.size());
  }
  const uint16_t total = index.bookCount();
  std::string author;
  std::string currentAuthor;
  int currentFolder = -1;
  uint16_t currentRow = 0xFFFF;
  if (index.recentRowsFor(&identity, 1, &currentRow) && currentRow != 0xFFFF &&
      index.readRecord(index.ordinalForRow(library::SortOrder::RecentAsc, currentRow), record)) {
    currentFolder = record.folderId;
    if (!index.readAuthorIdentity(record, currentAuthor)) currentAuthor.clear();
  }

  const auto candidates = makeUniqueNoThrow<Candidate[]>(total);
  if (!candidates) {
    LOG_ERR("NEXT", "OOM: %u candidates", static_cast<unsigned>(total));
    return picks;
  }
  size_t count = 0;
  size_t folderSize = 0;
  for (uint16_t i = 0; i < total; ++i) {
    if (!index.readRecord(i, record)) continue;
    const bool sameAuthor =
        !currentAuthor.empty() && index.readAuthorIdentity(record, author) && author == currentAuthor;
    const bool sameFolder = record.folderId == currentFolder;
    if (sameFolder) ++folderSize;
    const uint16_t score = sameAuthor ? SAME_AUTHOR_SCORE : 0;
    candidates[count++] = {record.fileSize, i, score, sameAuthor, sameFolder};
  }
  const auto folderScore = static_cast<uint16_t>(SAME_FOLDER_SCORE * (count - folderSize) / std::max<size_t>(1, count));
  for (size_t i = 0; i < count; ++i) {
    if (candidates[i].sameFolder) candidates[i].score += folderScore;
  }
  scoreThemes(candidates.get(), count, identity.fileSize);
  // A fixed shuffle per current book: varied between books, steady for one.
  const auto shuffle = [&](const Candidate& candidate) {
    const uint32_t mixed = (candidate.fileSize ^ static_cast<uint32_t>(identity.pathHash)) * 2654435761u;
    return mixed ^ (mixed >> 15);
  };
  std::sort(candidates.get(), candidates.get() + count, [&](const Candidate& a, const Candidate& b) {
    return a.score != b.score ? a.score > b.score : shuffle(a) < shuffle(b);
  });

  int sameAuthor = 0;
  int checks = 0;
  for (size_t i = 0; i < count; ++i) {
    const auto& candidate = candidates[i];
    if (picks.size() >= wanted || checks >= MAX_PROGRESS_CHECKS) break;
    if (candidate.sameAuthor && sameAuthor >= MAX_SAME_AUTHOR) continue;
    RecentBook book;
    if (!index.readRecord(candidate.ordinal, record) || !index.readPath(record, book.path) ||
        listed(shown, book.path)) {
      continue;
    }
    ++checks;
    if (!isUnread(book)) continue;
    if (!index.readTitle(record, book.title) && !index.readName(record, book.title)) continue;
    index.readAuthor(record, book.author);
    if (candidate.sameAuthor) ++sameAuthor;
    LOG_DBG("NEXT", "%u %s", static_cast<unsigned>(candidate.score), book.title.c_str());
    picks.push_back(std::move(book));
  }
  LOG_DBG("NEXT", "%u suggestions from %u books, %d checked", static_cast<unsigned>(picks.size()),
          static_cast<unsigned>(total), checks);
  return picks;
}
}  // namespace

void refreshCurrentBook() {
  const std::string current = READING_LIST.getCurrent().path;
  if (!current.empty()) {
    if (Storage.exists(current.c_str()) && loadBookProgress(current) < FINISHED) return;
    READING_LIST.clearCurrent();
  }
  for (const auto& book : RECENT_BOOKS.getBooks()) {
    if (RecentBooksStore::isMissing(book)) continue;
    if (loadBookProgress(book.path) < FINISHED) READING_LIST.setCurrent(book.path, book.title, book.author, false);
    return;
  }
}

void setCurrentBook(const std::string& path, const std::string& title, const std::string& author) {
  const std::string previous = READING_LIST.getCurrent().path;
  const bool keep = path != previous && !previous.empty() && Storage.exists(previous.c_str()) &&
                    loadBookProgress(previous) < FINISHED;
  // Never lose an unfinished book for want of room: it stays current instead.
  if (keep && READING_LIST.isFull() && !READING_LIST.contains(path)) return;
  READING_LIST.setCurrent(path, title, author, keep);
}

void pruneFinishedUpNext() {
  const auto list = READING_LIST.getBooks();  // a copy: the loop removes from the list
  for (const auto& entry : list) {
    if (loadBookProgress(entry.path) >= FINISHED) READING_LIST.removeByPath(entry.path);
  }
}

void appendUpNext(std::vector<RecentBook>& books, const size_t maxBooks) {
  const auto& current = READING_LIST.getCurrent();
  if (!current.path.empty() && books.size() < maxBooks && !listed(books, current.path)) {
    books.push_back({current.path, current.title, current.author, ""});
  }
  const auto list = READING_LIST.getBooks();  // a copy: finished books are removed below
  for (const auto& entry : list) {
    if (books.size() >= maxBooks) return;
    RecentBook book{entry.path, entry.title, entry.author, ""};
    if (listed(books, book.path) || RecentBooksStore::isMissing(book)) continue;
    if (loadBookProgress(book.path) >= FINISHED) {
      READING_LIST.removeByPath(book.path);
      continue;
    }
    books.push_back(std::move(book));
  }
}

void appendSuggestions(std::vector<RecentBook>& books, const size_t maxBooks, library::LibraryIndexFile& index,
                       library::ClixRecord& record) {
  if (books.empty() || books.size() >= maxBooks) return;
  const size_t wanted = maxBooks - books.size();
  const bool keep = lastPicks.current == books.front().path && lastPicks.wanted == wanted &&
                    lastPicks.librarySize == index.header().selfSize &&
                    lastPicks.themeRevision == book_themes::revision() &&
                    std::all_of(lastPicks.books.begin(), lastPicks.books.end(), isUnread);
  if (!keep) {
    lastPicks.books = pickSuggestions(books, wanted, index, record);
    lastPicks.current = index.ioFailed() ? "" : books.front().path;
    lastPicks.wanted = wanted;
    lastPicks.librarySize = index.header().selfSize;
    lastPicks.themeRevision = book_themes::revision();
  }
  books.insert(books.end(), lastPicks.books.begin(), lastPicks.books.end());
}

std::vector<RecentBook> booksToReadAfter(const std::string& finishedPath, const size_t maxBooks, size_t& upNextCount) {
  std::vector<RecentBook> books{{finishedPath, "", "", ""}};  // what the picks are like
  const size_t wanted = maxBooks + 1;
  const auto add = [&](const ReadingListStore::Book& entry) {
    RecentBook book{entry.path, entry.title, entry.author, ""};
    if (entry.path.empty() || books.size() >= wanted || listed(books, book.path) || RecentBooksStore::isMissing(book) ||
        loadBookProgress(book.path) >= FINISHED) {
      return;
    }
    books.push_back(std::move(book));
  };
  add(READING_LIST.getCurrent());
  for (const auto& entry : READING_LIST.getBooks()) add(entry);
  upNextCount = books.size() - 1;

  if (books.size() < wanted) {
    struct LibraryReader {
      library::LibraryIndexFile index;
      library::ClixRecord record;
    };
    const auto reader = makeUniqueNoThrow<LibraryReader>();
    if (!reader) {
      LOG_ERR("NEXT", "OOM: library index");
    } else if (reader->index.open(library::libraryIndexPath())) {
      auto picks = pickSuggestions(books, wanted - books.size(), reader->index, reader->record);
      std::move(picks.begin(), picks.end(), std::back_inserter(books));
    }
  }
  books.erase(books.begin());
  return books;
}
