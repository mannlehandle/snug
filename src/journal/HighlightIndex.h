#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Every highlight on the card, newest first, whichever book it is in. Only where each one
// is gets kept in memory; its words stay on the card.
class HighlightIndex {
 public:
#if defined(CONFIG_IDF_TARGET_ESP32S3) && CONFIG_IDF_TARGET_ESP32S3
  static constexpr size_t MAX_HIGHLIGHTS = 2000;
#else
  static constexpr size_t MAX_HIGHLIGHTS = 500;
#endif

  // Reads the highlights of every book again. Past the maximum the oldest are left out.
  // False when there is no memory for the list.
  bool load();

  size_t count() const { return used; }
  const std::string& bookTitle(size_t index) const { return books[entries[index].book].title; }
  // The book on the card, or empty when it is no longer there.
  std::string bookPath(size_t index) const;
  // The start of the words, on one line. out needs clippingPreview::BUFFER_BYTES.
  bool readPreview(size_t index, char* out, size_t outSize) const;
  // chapter needs CLIPPING_CHAPTER_TITLE_MAX bytes; it is empty when the chapter has no name.
  bool readChapter(size_t index, char* chapter) const;
  bool readText(size_t index, std::string& out) const;
  // Deletes it from its book as well, then reads everything again.
  bool remove(size_t index);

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
    std::string title;
    uint8_t version;
  };

  static bool newer(const Entry& a, const Entry& b);
  void readBook(const std::string& file);
  void add(const Entry& entry);

  std::unique_ptr<Entry[]> entries;
  size_t used = 0;
  std::vector<Book> books;
};
