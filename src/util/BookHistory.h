#pragma once

#include <cstdint>
#include <string>

// How one book has been read, over all its sessions.
struct BookHistory {
  // Whole-book progress that counts as finished, in basis points.
  static constexpr uint16_t FINISHED_BP = 9900;

  int64_t started = 0;    // Unix time of the first session
  int64_t lastRead = 0;   // end of the latest one
  uint32_t seconds = 0;   // active reading
  uint16_t furthest = 0;  // whole-book progress reached, in basis points

  bool empty() const { return started == 0; }
  // Starting a finished book from the top begins a new reading of it.
  void addSession(int64_t start, uint32_t sessionSeconds, uint16_t fromBp, uint16_t toBp);
};

// Kept beside the book's reading cache, and rebuilt from the session log when missing.
// Returns an empty history for a book with no sessions.
BookHistory loadBookHistory(const std::string& bookPath);

// Call once the session is in the log; logged is whether it got there.
void saveBookSession(const std::string& bookPath, int64_t start, uint32_t seconds, uint16_t fromBp, uint16_t toBp,
                     bool logged);
