#pragma once

#include <cstdint>

// How fast this reader gets through text, in milliseconds per visible character, so
// a change of font size or screen does not upset it. Fixed-size, no I/O: the owner
// keeps the two totals between sessions.
class ReadingPace {
 public:
  void restore(uint32_t milliseconds, uint32_t characters);
  uint32_t milliseconds() const { return totalMs; }
  uint32_t characters() const { return totalCharacters; }

  // Call each time a page is on screen. Only a step to the next page of the same
  // chapter counts as reading; drawing the same page again leaves its timer running.
  void pageShown(uint32_t nowMs, int chapter, int page, uint32_t textOffset);
  // Forget the page on screen: the next one shown starts a new timer.
  void pause() { hasPage = false; }

  // False until enough has been read to judge.
  bool known() const { return totalCharacters >= MIN_CHARACTERS; }
  // Whole minutes for this much text, rounded to the nearest. 0 when unknown or under half a minute.
  uint32_t minutesFor(uint32_t characterCount) const;

 private:
  static constexpr uint32_t MIN_CHARACTERS = 3000;

  void addSample(uint32_t elapsedMs, uint32_t characterCount);

  uint32_t totalMs = 0;
  uint32_t totalCharacters = 0;
  uint32_t shownAtMs = 0;
  uint32_t shownOffset = 0;
  int shownChapter = 0;
  int shownPage = 0;
  bool hasPage = false;
};
