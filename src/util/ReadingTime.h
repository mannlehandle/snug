#pragma once

#include <cstdint>
#include <string>

// "12 min left in chapter", in the interface language.
std::string timeLeftInChapter(uint32_t minutes);

// "9 hr 20 min of reading"
std::string readingDuration(uint32_t minutes);

// "January 1", with the year when it was not this one. month is 1 to 12.
std::string calendarDate(int year, int month, int day);

// "9 hr 20 min"
std::string shortDuration(uint32_t minutes);

// "January: 9 hr 20 min, 2 books finished"
std::string monthOfReading(int month, uint32_t minutes, int finished);

// "Started on December 12", with the year when it was not this one.
std::string startedOn(int64_t epoch);
