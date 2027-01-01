#include "util/BookThemeIndex.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <HalPowerManager.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>

namespace book_themes {
namespace {
constexpr char INDEX_PATH[] = "/.crosspoint/themes.bin";
// Change the last character when the terms or the record change: an old file is
// then started again.
constexpr char MAGIC[4] = {'T', 'H', 'M', '1'};
constexpr size_t RECORDS_PER_READ = 64;
// Records of deleted books are never looked for, only counted: past this many
// beyond the library, start again.
constexpr size_t MAX_STALE = 512;

// Index entries looked at in one step, so a large known library does not hold up input.
constexpr int MAX_LOOKUPS = 64;

uint32_t currentRevision = 0;
// Index size of the library last gone through, so each visit to Home does not do it again.
uint32_t completedLibrary = 0;

bool append(const themes::BookTerms& book) {
  HalFile file = Storage.open(INDEX_PATH, O_RDWR | O_CREAT);
  if (!file) return false;
  // A write cut short by a power loss leaves part of a record: write over it.
  const size_t size = file.size();
  size_t end = sizeof(MAGIC);
  if (size < sizeof(MAGIC)) {
    if (!file.seekSet(0) || file.write(MAGIC, sizeof(MAGIC)) != sizeof(MAGIC)) return false;
  } else {
    end += (size - sizeof(MAGIC)) / sizeof(book) * sizeof(book);
  }
  const bool written = file.seekSet(end) && file.write(&book, sizeof(book)) == sizeof(book);
  return file.close() && written;
}
}  // namespace

ReadResult forEach(const std::function<bool(const themes::BookTerms&)>& visit) {
  if (!Storage.exists(INDEX_PATH)) return ReadResult::Missing;
  HalFile file;
  if (!Storage.openFileForRead("THEMES", INDEX_PATH, file)) return ReadResult::Failed;
  const size_t size = file.size();
  if (size < sizeof(MAGIC)) return ReadResult::Obsolete;
  char magic[sizeof(MAGIC)];
  if (file.read(magic, sizeof(magic)) != sizeof(magic)) return ReadResult::Failed;
  if (memcmp(magic, MAGIC, sizeof(magic)) != 0) return ReadResult::Obsolete;
  const auto records = makeUniqueNoThrow<themes::BookTerms[]>(RECORDS_PER_READ);
  if (!records) {
    LOG_ERR("THEMES", "OOM: records");
    return ReadResult::Failed;
  }
  size_t left = (size - sizeof(MAGIC)) / sizeof(themes::BookTerms);
  while (left > 0) {
    const size_t count = std::min(left, RECORDS_PER_READ);
    const size_t bytes = count * sizeof(themes::BookTerms);
    if (file.read(records.get(), bytes) != static_cast<int>(bytes)) return ReadResult::Failed;
    for (size_t i = 0; i < count; ++i) {
      if (records[i].valid() && !visit(records[i])) return ReadResult::Ok;
    }
    left -= count;
  }
  return ReadResult::Ok;
}

uint32_t revision() { return currentRevision; }

Indexer::~Indexer() {
  if (added == 0) return;
  ++currentRevision;
  LOG_DBG("THEMES", "%u books read", static_cast<unsigned>(added));
}

bool Indexer::isKnown(const uint32_t fileSize) const {
  return std::binary_search(known.begin(), known.end(), fileSize);
}

bool Indexer::start() {
  started = true;
  library::LibraryIndexFile index;
  if (!index.open(library::libraryIndexPath()) || index.header().selfSize == completedLibrary) return false;
  const ReadResult result = forEach([this](const themes::BookTerms& book) {
    known.push_back(book.fileSize);
    return true;
  });
  if (result == ReadResult::Failed) return false;
  if (result == ReadResult::Obsolete || known.size() > index.bookCount() + MAX_STALE) {
    known.clear();
    if (!Storage.remove(INDEX_PATH)) return false;
  }
  std::sort(known.begin(), known.end());
  return true;
}

bool Indexer::step() {
  HalPowerManager::Lock powerLock;  // unzipping at the idle clock would hold up the buttons
  if (!started && !start()) return false;
  auto index = makeUniqueNoThrow<library::LibraryIndexFile>();
  auto record = makeUniqueNoThrow<library::ClixRecord>();
  if (!index || !record || !index->open(library::libraryIndexPath())) return false;
  std::string path;
  for (int lookups = 0; nextOrdinal < index->bookCount(); ++lookups) {
    if (lookups >= MAX_LOOKUPS) return true;
    if (!index->readRecord(nextOrdinal++, *record)) return false;
    if (isKnown(record->fileSize) || !index->readPath(*record, path) || !FsHelpers::hasEpubExtension(path)) continue;
    index->close();

    themes::Collector collector;
    if (!Epub(path, "/.crosspoint").loadThemes(collector)) {
      // Moved, damaged, or short of memory. Left out rather than saved as a book
      // with no themes, so it is tried again after a restart.
      LOG_DBG("THEMES", "cannot read %s", path.c_str());
      return true;
    }
    themes::BookTerms book = collector.finish();
    book.fileSize = record->fileSize;
    if (!append(book)) {
      LOG_ERR("THEMES", "cannot save themes");
      return false;
    }
    known.insert(std::lower_bound(known.begin(), known.end(), book.fileSize), book.fileSize);
    ++added;
    return true;
  }
  completedLibrary = index->header().selfSize;
  return false;
}

}  // namespace book_themes
