#pragma once

#include <BookThemes.h>
#include <HalStorage.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

// Genres and themes of the library's books, kept in one file on the card. Books
// are read once each, a few a second, while the home screen is idle.
namespace book_themes {

enum class ReadResult : uint8_t {
  Ok,
  Missing,
  Obsolete,  // not this version's file: start again
  Failed,    // the card or memory, perhaps only this time: keep the file
};

// Every stored book in turn, in no order. Stops when visit returns false.
ReadResult forEach(const std::function<bool(const themes::BookTerms&)>& visit);

// Goes up when an Indexer that added books is done or dropped, so suggestions made
// before it can be made again.
uint32_t revision();

class Indexer {
 public:
  Indexer() = default;
  ~Indexer();
  Indexer(const Indexer&) = delete;
  Indexer& operator=(const Indexer&) = delete;

  // Reads at most one book. False once there is nothing left to do.
  bool step();

 private:
  bool start();
  bool isKnown(uint32_t fileSize) const;

  bool started = false;
  uint16_t nextOrdinal = 0;
  uint16_t added = 0;
  std::vector<uint32_t> known;  // file sizes, sorted
};

}  // namespace book_themes
