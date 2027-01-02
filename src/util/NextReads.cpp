#include "util/NextReads.h"

#include <HalStorage.h>
#include <LibraryText.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "ReadingListStore.h"
#include "util/BookProgress.h"

namespace {
constexpr int FINISHED = 100;
constexpr int MAX_SAME_AUTHOR = 2;
// Each check opens files in the book's cache, so a shelf of read books must not stall Home.
constexpr int MAX_PROGRESS_CHECKS = 40;

enum Closeness : uint8_t { SAME_AUTHOR, SAME_FOLDER, OTHER };

struct Candidate {
  uint32_t shuffle;
  uint16_t ordinal;
  Closeness closeness;
};

struct Picks {
  std::string current;
  size_t wanted = 0;
  uint32_t librarySize = 0;  // the index they came from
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
  for (uint16_t i = 0; i < total; ++i) {
    if (!index.readRecord(i, record)) continue;
    Closeness closeness = record.folderId == currentFolder ? SAME_FOLDER : OTHER;
    if (!currentAuthor.empty() && index.readAuthorIdentity(record, author) && author == currentAuthor) {
      closeness = SAME_AUTHOR;
    }
    // A fixed shuffle per current book: varied between books, steady for one.
    const uint32_t shuffle = (record.fileSize ^ static_cast<uint32_t>(identity.pathHash)) * 2654435761u;
    candidates[count++] = {shuffle ^ (shuffle >> 15), i, closeness};
  }
  std::sort(candidates.get(), candidates.get() + count, [](const Candidate& a, const Candidate& b) {
    return a.closeness != b.closeness ? a.closeness < b.closeness : a.shuffle < b.shuffle;
  });

  int sameAuthor = 0;
  int checks = 0;
  for (size_t i = 0; i < count; ++i) {
    const auto& candidate = candidates[i];
    if (picks.size() >= wanted || checks >= MAX_PROGRESS_CHECKS) break;
    if (candidate.closeness == SAME_AUTHOR && sameAuthor >= MAX_SAME_AUTHOR) continue;
    RecentBook book;
    if (!index.readRecord(candidate.ordinal, record) || !index.readPath(record, book.path) ||
        listed(shown, book.path)) {
      continue;
    }
    ++checks;
    if (!isUnread(book)) continue;
    if (!index.readTitle(record, book.title) && !index.readName(record, book.title)) continue;
    index.readAuthor(record, book.author);
    if (candidate.closeness == SAME_AUTHOR) ++sameAuthor;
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
                    std::all_of(lastPicks.books.begin(), lastPicks.books.end(), isUnread);
  if (!keep) {
    lastPicks.books = pickSuggestions(books, wanted, index, record);
    lastPicks.current = index.ioFailed() ? "" : books.front().path;
    lastPicks.wanted = wanted;
    lastPicks.librarySize = index.header().selfSize;
  }
  books.insert(books.end(), lastPicks.books.begin(), lastPicks.books.end());
}
