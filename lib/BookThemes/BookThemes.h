#pragma once

// What a book is about, as a few small numbers.
//
// Genre tags come from the package's <dc:subject>; the blurb (<dc:description>)
// only adds themes from a fixed word list, since its other words are mostly
// publicity. Free of HalStorage and Arduino so it is host-testable.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace themes {

inline constexpr size_t MAX_TAGS = 16;
inline constexpr size_t MAX_BLURB = 12;
inline constexpr size_t MAX_TERMS = MAX_TAGS + MAX_BLURB;

#pragma pack(push, 1)
// One book on disk. fileSize is the whole identity: it survives a rename or a
// move, and two different books of the same size only cost a worse suggestion.
struct BookTerms {
  uint32_t fileSize = 0;
  uint8_t tagCount = 0;
  uint8_t blurbCount = 0;
  uint16_t terms[MAX_TERMS] = {};  // tags, then blurb themes
  uint16_t reserved = 0;

  size_t count() const { return tagCount + blurbCount; }
  bool valid() const { return tagCount <= MAX_TAGS && blurbCount <= MAX_BLURB; }
  // How much a term says about this book: a tag 1, a blurb theme 0.5, absent 0.
  float weight(uint16_t term) const;
};
#pragma pack(pop)
static_assert(sizeof(BookTerms) == 64, "BookTerms must be exactly 64 bytes");

// Fed by the package parser, in pieces of any size.
class Collector {
 public:
  void subjectText(const char* text, size_t len);
  void endSubject();
  void blurbText(const char* text, size_t len);
  void endBlurb();

  // Also copies the blurb here as it arrives, as far as MAX_KEPT_BLURB bytes.
  void keepBlurb(std::string& out) { keptBlurb = &out; }

  // Call once, after the last piece. Leaves fileSize for the caller.
  BookTerms finish() const;

 private:
  static constexpr size_t MAX_TAG_BYTES = 48;
  static constexpr size_t MAX_WORD_BYTES = 16;
  static constexpr size_t MAX_KEPT_BLURB = 6144;

  void endTag();
  void addTag(std::string_view tag);
  void endWord();

  std::array<uint16_t, MAX_TAGS> tags{};
  std::array<uint16_t, MAX_BLURB> blurb{};
  uint8_t tagCount = 0;
  uint8_t blurbCount = 0;
  std::string tag;
  std::string* keptBlurb = nullptr;
  char word[MAX_WORD_BYTES];
  uint8_t wordLen = 0;
  bool inMarkup = false;
};

// Scores books against one book. Feed the whole library to addToLibrary() first:
// a shared genre counts for more when few books have it.
class Matcher {
 public:
  explicit Matcher(const BookTerms& book) : book(book) {}
  void addToLibrary(const BookTerms& other);
  void finishLibrary();
  // 0 when nothing is shared, around 1 for a close match.
  float score(const BookTerms& other) const;

 private:
  BookTerms book;
  uint16_t librarySize = 0;
  std::array<uint16_t, MAX_TERMS> sharedBy{};
  std::array<float, MAX_TERMS> rarity{};
  float norm = 1.0f;
};

}  // namespace themes
