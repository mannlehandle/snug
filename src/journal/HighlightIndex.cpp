#include "journal/HighlightIndex.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Serialization.h>

#include <algorithm>
#include <cstring>

#include "ClippingStore.h"
#include "clippings/ClippingPreview.h"

namespace {
constexpr char READ_FOLDER[] = "/Read/";
constexpr size_t TIMESTAMP_AT = 16;  // after the eight page and word numbers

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

bool HighlightIndex::load() {
  used = 0;
  books.clear();
  if (!entries) entries = makeUniqueNoThrow<Entry[]>(MAX_HIGHLIGHTS);
  if (!entries) {
    LOG_ERR("JRNL", "OOM: highlights");
    return false;
  }
  if (!Storage.exists(ClippingStore::DIRECTORY)) return true;
  // The names first: the card is read through one open file at a time.
  std::vector<std::string> files;
  {
    HalFile folder = Storage.open(ClippingStore::DIRECTORY);
    if (!folder || !folder.isDirectory()) return true;
    char name[64];
    while (HalFile file = folder.openNextFile()) {
      const size_t length = file.getName(name, sizeof(name));
      if (length > 0 && length < sizeof(name) && !file.isDirectory() && endsWith(name, ".bin")) {
        files.emplace_back(std::string(ClippingStore::DIRECTORY) + "/" + name);
      }
    }
  }
  std::sort(files.begin(), files.end());
  for (const auto& file : files) readBook(file);
  std::sort(entries.get(), entries.get() + used, newer);
  return true;
}

void HighlightIndex::readBook(const std::string& file) {
  HalFile in;
  if (!Storage.openFileForRead("JRNL", file, in)) return;
  uint8_t version = 0;
  uint16_t total = 0;
  Book book;
  std::string skipped;
  if (!serialization::tryReadPod(in, version) || !serialization::tryReadPod(in, total) ||
      ClippingStore::recordHeaderSize(version) == 0 ||
      !serialization::tryReadString(in, book.title, CLIPPING_TEXT_MAX) ||
      !serialization::tryReadString(in, skipped, CLIPPING_TEXT_MAX) ||
      !serialization::tryReadString(in, skipped, CLIPPING_TEXT_MAX)) {
    LOG_ERR("JRNL", "cannot read %s", file.c_str());
    return;
  }
  if (total == 0) return;
  book.file = file;
  book.version = version;
  Entry entry{};
  entry.book = static_cast<uint16_t>(books.size());
  books.push_back(std::move(book));
  const size_t headerSize = ClippingStore::recordHeaderSize(version);
  uint8_t header[ClippingStore::MAX_RECORD_HEADER];
  for (uint16_t i = 0; i < total; ++i) {
    if (in.read(header, headerSize) != static_cast<int>(headerSize)) break;
    const size_t lengthSize = ClippingStore::textLengthSize(version);
    uint32_t length = 0;
    memcpy(&length, header + headerSize - lengthSize, lengthSize);
    memcpy(&entry.timestamp, header + TIMESTAMP_AT, sizeof(entry.timestamp));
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

std::string HighlightIndex::bookPath(const size_t index) const {
  if (index >= used) return {};
  const std::string& file = books[entries[index].book].file;
  std::string path;
  {
    HalFile in;
    uint8_t version = 0;
    uint16_t total = 0;
    std::string skipped;
    if (!Storage.openFileForRead("JRNL", file, in) || !serialization::tryReadPod(in, version) ||
        !serialization::tryReadPod(in, total) || !serialization::tryReadString(in, skipped, CLIPPING_TEXT_MAX) ||
        !serialization::tryReadString(in, skipped, CLIPPING_TEXT_MAX) ||
        !serialization::tryReadString(in, path, CLIPPING_TEXT_MAX)) {
      return {};
    }
  }
  if (Storage.exists(path.c_str())) return path;
  // The file keeps the path from before a finished book was moved.
  path = READ_FOLDER + path.substr(path.find_last_of('/') + 1);
  return Storage.exists(path.c_str()) ? path : std::string();
}

bool HighlightIndex::remove(const size_t index) {
  if (index >= used) return false;
  const Entry entry = entries[index];
  bool removed = false;
  {
    const auto store = makeUniqueNoThrow<ClippingStore>();
    if (!store || !store->loadFile(books[entry.book].file)) return false;
    removed = store->removeClippingAt(entry.record);
  }
  return load() && removed;
}
