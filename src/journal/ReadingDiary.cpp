#include "journal/ReadingDiary.h"

#include <Logging.h>
#include <Memory.h>

#include <algorithm>

bool ReadingDiary::begin() {
  used = 0;
  titles.clear();
  months.clear();
  if (!entries) entries = makeUniqueNoThrow<Entry[]>(MAX_ENTRIES);
  if (!entries) LOG_ERR("JRNL", "OOM: diary");
  return entries != nullptr;
}

int ReadingDiary::findBook(const char* title) const {
  // The book is usually the one from the session before.
  for (int i = static_cast<int>(titles.size()) - 1; i >= 0; --i) {
    if (titles[i] == title) return i;
  }
  return -1;
}

void ReadingDiary::dropOldest() {
  const uint16_t book = entries[--used].book;
  const bool kept = std::any_of(entries.get(), entries.get() + used, [&](const Entry& e) { return e.book == book; });
  if (!kept) titles[book].clear();
}

void ReadingDiary::add(const struct tm& start, const uint32_t seconds, const char* title, const bool finished) {
  if (!entries || seconds == 0) return;
  const Date date{static_cast<int16_t>(start.tm_year + 1900), static_cast<int8_t>(start.tm_mon + 1),
                  static_cast<int8_t>(start.tm_mday)};
  auto month = std::find_if(months.begin(), months.end(),
                            [&](const Month& m) { return m.year == date.year && m.month == date.month; });
  if (month == months.end()) month = months.insert(months.end(), Month{date.year, date.month});
  month->seconds += seconds;
  if (finished) ++month->finished;

  // Newest day first. The log is in order unless the clock was changed.
  Entry* const begin = entries.get();
  Entry* const day = std::find_if(begin, begin + used, [&](const Entry& e) { return e.date.key() <= date.key(); });
  if (used == MAX_ENTRIES && day == begin + used) return;
  int book = findBook(title);
  Entry* const same =
      std::find_if(day, begin + used, [&](const Entry& e) { return !(e.date == date) || e.book == book; });
  if (same != begin + used && same->date == date) {
    same->seconds += seconds;
    same->finished = same->finished || finished;
    return;
  }
  if (used == MAX_ENTRIES) dropOldest();
  if (book < 0 || titles[book] != title) book = findBook("");  // the place of a book that was dropped
  if (book < 0) {
    book = static_cast<int>(titles.size());
    titles.emplace_back();
  }
  titles[book] = title;
  ++used;
  std::move_backward(day, begin + used - 1, begin + used);
  *day = Entry{date, static_cast<uint16_t>(book), finished, seconds};
}

const ReadingDiary::Month* ReadingDiary::month(const int year, const int month) const {
  const auto found =
      std::find_if(months.begin(), months.end(), [&](const Month& m) { return m.year == year && m.month == month; });
  return found == months.end() ? nullptr : &*found;
}
