#include "journal/HighlightIndex.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Serialization.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "ClippingStore.h"
#include "clippings/ClippingPreview.h"

namespace {
constexpr char BACKUP[] = ".bin.bak";

bool endsWith(const char* text, const char* end) {
  const size_t length = strlen(text);
  const size_t endLength = strlen(end);
  return length >= endLength && strcmp(text + length - endLength, end) == 0;
}
}  // namespace

// Those with no date go last, in the order their books hold them.
bool HighlightIndex::newer(const Entry& a, const Entry& b) {
  if (a.timestamp != b.timestamp) return a.timestamp > b.timestamp;
  if (a.book != b.book) return a.book < b.book;
  return a.record > b.record;
}

// Fills in the file of each book. A save cut short by a flat battery leaves only its backup.
bool HighlightIndex::listFiles() {
  std::vector<std::string> backups;
  {
    HalFile folder = Storage.open(ClippingStore::DIRECTORY);
    if (!folder || !folder.isDirectory()) return false;
    char name[64];
    while (HalFile file = folder.openNextFile()) {
      const size_t length = file.getName(name, sizeof(name));
      if (length == 0 || length >= sizeof(name) || file.isDirectory()) continue;
      const std::string path = std::string(ClippingStore::DIRECTORY) + "/" + name;
      if (endsWith(name, BACKUP)) {
        backups.push_back(path.substr(0, path.size() - 4));
      } else if (endsWith(name, ".bin")) {
        if (bookCount == MAX_BOOKS) {
          LOG_ERR("JRNL", "more than %u books with highlights", static_cast<unsigned>(MAX_BOOKS));
          break;
        }
        books[bookCount++].file = path;
      }
    }
  }
  for (const auto& path : backups) {
    if (bookCount == MAX_BOOKS || Storage.exists(path.c_str())) continue;
    if (Storage.rename((path + ".bak").c_str(), path.c_str())) books[bookCount++].file = path;
  }
  // A steady order, whatever the card's, for highlights without a date.
  std::sort(books.get(), books.get() + bookCount, [](const Book& a, const Book& b) { return a.file < b.file; });
  return true;
}

bool HighlightIndex::load(const std::function<void()>& onMany) {
  constexpr size_t MANY_BOOKS = 20;
  used = 0;
  bookCount = 0;
  if (!entries) entries = makeUniqueNoThrow<Entry[]>(MAX_HIGHLIGHTS);
  if (!books) books = makeUniqueNoThrow<Book[]>(MAX_BOOKS);
  if (!entries || !books) {
    LOG_ERR("JRNL", "OOM: highlights");
    return false;
  }
  if (!Storage.exists(ClippingStore::DIRECTORY) || !listFiles()) return true;
  if (bookCount >= MANY_BOOKS) onMany();
  for (size_t i = 0; i < bookCount; ++i) readBook(static_cast<uint16_t>(i));
  std::sort(entries.get(), entries.get() + used, newer);
  return true;
}

void HighlightIndex::readBook(const uint16_t place) {
  Book& book = books[place];
  HalFile in;
  if (!Storage.openFileForRead("JRNL", book.file, in)) return;
  uint8_t version = 0;
  uint16_t total = 0;
  std::string path;
  if (!serialization::tryReadPod(in, version) || !serialization::tryReadPod(in, total) ||
      ClippingStore::recordHeaderSize(version) == 0 ||
      !serialization::tryReadString(in, book.title, CLIPPING_TEXT_MAX) ||
      !serialization::tryReadString(in, book.author, CLIPPING_TEXT_MAX) ||
      !serialization::tryReadString(in, path, CLIPPING_TEXT_MAX)) {
    LOG_ERR("JRNL", "cannot read %s", book.file.c_str());
    return;
  }
  if (book.title.empty()) {
    book.title = path.substr(path.find_last_of('/') + 1);
    book.title.resize(std::min(book.title.size(), book.title.find_last_of('.')));
  }
  book.version = version;
  Entry entry{};
  entry.book = place;
  const size_t headerSize = ClippingStore::recordHeaderSize(version);
  uint8_t header[ClippingStore::MAX_RECORD_HEADER];
  for (uint16_t i = 0; i < total; ++i) {
    if (in.read(header, headerSize) != static_cast<int>(headerSize)) break;
    const size_t lengthSize = ClippingStore::textLengthSize(version);
    uint32_t length = 0;
    memcpy(&length, header + headerSize - lengthSize, lengthSize);
    memcpy(&entry.timestamp, header + ClippingStore::TIMESTAMP_OFFSET, sizeof(entry.timestamp));
    entry.textOffset = static_cast<uint32_t>(in.position());
    entry.textLength = static_cast<uint16_t>(std::min<uint32_t>(length, CLIPPING_TEXT_MAX));
    entry.record = i;
    if (length > static_cast<uint32_t>(in.available()) || (length > 0 && !in.seekCur(length))) break;
    add(entry);
  }
}

void HighlightIndex::add(const Entry& entry) {
  Entry* const begin = entries.get();
  if (used < MAX_HIGHLIGHTS) {
    begin[used++] = entry;
    // Once full, the oldest stays at the front, ready to make room.
    if (used == MAX_HIGHLIGHTS) std::make_heap(begin, begin + used, newer);
    return;
  }
  if (!newer(entry, begin[0])) return;
  std::pop_heap(begin, begin + used, newer);
  begin[used - 1] = entry;
  std::push_heap(begin, begin + used, newer);
}

bool HighlightIndex::readPreview(const size_t index, char* out, const size_t outSize) const {
  if (outSize > 0) out[0] = '\0';
  if (index >= used) return false;
  const Entry& entry = entries[index];
  HalFile in;
  size_t length = 0;
  return Storage.openFileForRead("JRNL", books[entry.book].file, in) && in.seek(entry.textOffset) &&
         clippingPreview::read(in, entry.textLength, out, outSize, length);
}

bool HighlightIndex::readChapter(const size_t index, char* chapter) const {
  chapter[0] = '\0';
  if (index >= used) return false;
  const Entry& entry = entries[index];
  const Book& book = books[entry.book];
  const size_t before = ClippingStore::textLengthSize(book.version) + CLIPPING_CHAPTER_TITLE_MAX;
  HalFile in;
  if (!Storage.openFileForRead("JRNL", book.file, in) || !in.seek(entry.textOffset - before)) return false;
  if (in.read(reinterpret_cast<uint8_t*>(chapter), CLIPPING_CHAPTER_TITLE_MAX) !=
      static_cast<int>(CLIPPING_CHAPTER_TITLE_MAX)) {
    chapter[0] = '\0';
    return false;
  }
  chapter[CLIPPING_CHAPTER_TITLE_MAX - 1] = '\0';
  return true;
}

bool HighlightIndex::readText(const size_t index, std::string& out) const {
  out.clear();
  if (index >= used) return false;
  const Entry& entry = entries[index];
  HalFile in;
  if (!Storage.openFileForRead("JRNL", books[entry.book].file, in) || !in.seek(entry.textOffset)) return false;
  out.resize(entry.textLength);
  if (in.read(reinterpret_cast<uint8_t*>(out.data()), out.size()) == static_cast<int>(out.size())) return true;
  out.clear();
  return false;
}

std::string HighlightIndex::savedBookPath(const size_t index) const {
  if (index >= used) return {};
  HalFile in;
  uint8_t version = 0;
  uint16_t total = 0;
  std::string path;
  // The title, the author, then the path.
  const bool read = Storage.openFileForRead("JRNL", books[entries[index].book].file, in) &&
                    serialization::tryReadPod(in, version) && serialization::tryReadPod(in, total) &&
                    serialization::tryReadString(in, path, CLIPPING_TEXT_MAX) &&
                    serialization::tryReadString(in, path, CLIPPING_TEXT_MAX) &&
                    serialization::tryReadString(in, path, CLIPPING_TEXT_MAX);
  return read ? path : std::string();
}

bool HighlightIndex::isFrom(const size_t index, const std::string& path) const {
  return index < used && ClippingStore::filePathFor(path) == books[entries[index].book].file;
}

bool HighlightIndex::remove(const size_t index, const std::function<void()>& onMany) {
  if (index >= used) return false;
  const Entry entry = entries[index];
  bool removed = false;
  {
    const auto store = makeUniqueNoThrow<ClippingStore>();
    if (!store || !store->loadFile(books[entry.book].file)) return false;
    removed = store->removeClippingAt(entry.record);
  }
  return load(onMany) && removed;
}
