#include "util/ReadingTime.h"

#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <ctime>

#include "sync/ReadingSessionLog.h"

namespace {
constexpr StrId MONTHS[12] = {StrId::STR_JANUARY,   StrId::STR_FEBRUARY, StrId::STR_MARCH,    StrId::STR_APRIL,
                              StrId::STR_MAY,       StrId::STR_JUNE,     StrId::STR_JULY,     StrId::STR_AUGUST,
                              StrId::STR_SEPTEMBER, StrId::STR_OCTOBER,  StrId::STR_NOVEMBER, StrId::STR_DECEMBER};
}  // namespace

std::string timeLeftInChapter(const uint32_t minutes) {
  if (minutes == 0) return tr(STR_TIME_LEFT_UNDER_MINUTE);
  char text[96];
  const int capped = static_cast<int>(std::min<uint32_t>(minutes, 99 * 60));
  if (capped < 60) {
    snprintf(text, sizeof(text), tr(STR_TIME_LEFT_MINUTES), capped);
  } else {
    snprintf(text, sizeof(text), tr(STR_TIME_LEFT_HOURS), capped / 60, capped % 60);
  }
  return text;
}

std::string readingDuration(const uint32_t minutes) {
  char text[96];
  if (minutes < 60) {
    snprintf(text, sizeof(text), tr(STR_READING_MINUTES), static_cast<int>(minutes));
  } else {
    snprintf(text, sizeof(text), tr(STR_READING_HOURS), static_cast<int>(minutes / 60), static_cast<int>(minutes % 60));
  }
  return text;
}

std::string shortDuration(const uint32_t minutes) {
  char text[48];
  if (minutes < 60) {
    snprintf(text, sizeof(text), tr(STR_DURATION_MINUTES), static_cast<int>(minutes));
  } else {
    snprintf(text, sizeof(text), tr(STR_DURATION_HOURS), static_cast<int>(minutes / 60),
             static_cast<int>(minutes % 60));
  }
  return text;
}

std::string calendarDate(const int year, const int month, const int day) {
  const auto now = static_cast<time_t>(readingSessionLog::clockNow());
  struct tm today{};
  localtime_r(&now, &today);
  char text[64];
  const char* name = I18N.get(MONTHS[month - 1]);
  if (now > 0 && year == today.tm_year + 1900) {
    snprintf(text, sizeof(text), tr(STR_DATE_DAY), name, day);
  } else {
    snprintf(text, sizeof(text), tr(STR_DATE_DAY_YEAR), name, day, year);
  }
  return text;
}

std::string monthOfReading(const int month, const uint32_t minutes, const int finished) {
  std::string text = std::string(I18N.get(MONTHS[month - 1])) + ": " + shortDuration(minutes);
  if (finished == 0) return text;
  char books[48];
  snprintf(books, sizeof(books), finished == 1 ? tr(STR_BOOKS_FINISHED_ONE) : tr(STR_BOOKS_FINISHED), finished);
  return text + ", " + books;
}

std::string startedOn(const int64_t epoch) {
  const auto started = static_cast<time_t>(epoch);
  const auto now = static_cast<time_t>(readingSessionLog::clockNow());
  struct tm date{};
  struct tm today{};
  localtime_r(&started, &date);
  localtime_r(&now, &today);
  char text[96];
  const char* month = I18N.get(MONTHS[date.tm_mon]);
  if (now > 0 && date.tm_year == today.tm_year) {
    snprintf(text, sizeof(text), tr(STR_STARTED_ON), month, date.tm_mday);
  } else {
    snprintf(text, sizeof(text), tr(STR_STARTED_ON_YEAR), month, date.tm_mday, date.tm_year + 1900);
  }
  return text;
}
