#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

// Every highlight on the card, newest first, whichever book it is in. Only where each one
// is gets kept in memory; its words stay on the card.
class HighlightIndex {
 public:
#if defined(CONFIG_IDF_TARGET_ESP32S3) && CONFIG_IDF_TARGET_ESP32S3
  static constexpr size_t MAX_HIGHLIGHTS = 2000;
  static constexpr size_t MAX_BOOKS = 500;
#else
  static constexpr size_t MAX_HIGHLIGHTS = 500;
  static constexpr size_t MAX_BOOKS = 120;
#endif

  // Reads the highlights of every book again. Past the maximum the oldest are left out.
  // False when there is no memory for the list. onMany is called before a read that takes a while.
  bool load(const std::function<void()>& onMany);

  size_t count() const { return used; }
  const std::string& bookTitle(size_t index) const { return books[entries[index].book].title; }
  const std::string& bookAuthor(size_t index) const { return books[entries[index].book].author; }
  // Where the book was when the highlight was saved.
  std::string savedBookPath(size_t index) const;
  // Whether the highlight belongs to the book at this path.
  bool isFrom(size_t index, const std::string& path) const;
  size_t textLength(size_t index) const { return entries[index].textLength; }
  // The start of the words, on one line. out needs clippingPreview::BUFFER_BYTES.
  bool readPreview(size_t index, char* out, size_t outSize) const;
  // chapter needs CLIPPING_CHAPTER_TITLE_MAX bytes; it is empty when the chapter has no name.
  bool readChapter(size_t index, char* chapter) const;
  bool readText(size_t index, std::string& out) const;
  // Deletes it from its book as well, then reads everything again.
  bool remove(size_t index, const std::function<void()>& onMany);

 private:
  struct Entry {
    uint32_t textOffset;
    uint32_t timestamp;  // 0 when the clock was not set
    uint16_t textLength;
    uint16_t book;
    uint16_t record;
  };
  struct Book {
    std::string file;
    std::string title;  // the file's name when the title isn't known
    std::string author;
    uint8_t version = 0;
  };

  static bool newer(const Entry& a, const Entry& b);
  bool listFiles();
  void readBook(uint16_t place);
  void add(const Entry& entry);

  std::unique_ptr<Entry[]> entries;
  size_t used = 0;
  std::unique_ptr<Book[]> books;
  size_t bookCount = 0;
};
