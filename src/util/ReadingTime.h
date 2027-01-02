#pragma once

#include <cstdint>
#include <string>

// "12 min left in chapter", in the interface language.
std::string timeLeftInChapter(uint32_t minutes);

// "9 hr 20 min of reading"
std::string readingDuration(uint32_t minutes);

// "Started on December 12", with the year when it was not this one.
std::string startedOn(int64_t epoch);
