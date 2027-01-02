#include "ReadingPace.h"

namespace {
// Beyond these a page was flipped past, or the reader was put down.
constexpr uint32_t MIN_MS_PER_CHARACTER = 10;   // about 1,000 words a minute
constexpr uint32_t MAX_MS_PER_CHARACTER = 300;  // about 35 words a minute
// Once the pace is known, a page this many times slower was a break, not reading.
constexpr uint32_t BREAK_FACTOR = 4;
// Short pages (a chapter heading, a picture) say little about pace.
constexpr uint32_t MIN_PAGE_CHARACTERS = 100;
constexpr uint32_t MAX_PAGE_CHARACTERS = 20000;
// At this size both totals are halved, so the last few chapters count most.
constexpr uint32_t MAX_TOTAL_CHARACTERS = 120000;
}  // namespace

void ReadingPace::restore(const uint32_t milliseconds, const uint32_t characters) {
  const uint64_t ms = milliseconds;
  const bool plausible = characters > 0 && characters <= MAX_TOTAL_CHARACTERS + MAX_PAGE_CHARACTERS &&
                         ms >= static_cast<uint64_t>(characters) * MIN_MS_PER_CHARACTER &&
                         ms <= static_cast<uint64_t>(characters) * MAX_MS_PER_CHARACTER;
  totalMs = plausible ? milliseconds : 0;
  totalCharacters = plausible ? characters : 0;
  hasPage = false;
}

void ReadingPace::pageShown(const uint32_t nowMs, const int chapter, const int page, const uint32_t textOffset) {
  if (hasPage && chapter == shownChapter && page == shownPage && textOffset == shownOffset) return;
  if (hasPage && chapter == shownChapter && page == shownPage + 1 && textOffset > shownOffset) {
    addSample(nowMs - shownAtMs, textOffset - shownOffset);
  }
  shownAtMs = nowMs;
  shownChapter = chapter;
  shownPage = page;
  shownOffset = textOffset;
  hasPage = true;
}

void ReadingPace::addSample(const uint32_t elapsedMs, const uint32_t characterCount) {
  if (characterCount < MIN_PAGE_CHARACTERS || characterCount > MAX_PAGE_CHARACTERS) return;
  if (elapsedMs < characterCount * MIN_MS_PER_CHARACTER || elapsedMs > characterCount * MAX_MS_PER_CHARACTER) return;
  if (known() && static_cast<uint64_t>(elapsedMs) * totalCharacters >
                     static_cast<uint64_t>(totalMs) * characterCount * BREAK_FACTOR) {
    return;
  }
  totalMs += elapsedMs;
  totalCharacters += characterCount;
  if (totalCharacters > MAX_TOTAL_CHARACTERS) {
    totalMs /= 2;
    totalCharacters /= 2;
  }
}

uint32_t ReadingPace::minutesFor(const uint32_t characterCount) const {
  if (!known()) return 0;
  const uint64_t ms = static_cast<uint64_t>(characterCount) * totalMs / totalCharacters;
  return static_cast<uint32_t>((ms + 30000) / 60000);
}
