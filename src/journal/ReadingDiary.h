#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

// What was read on which day, newest first, and what each month came to.
class ReadingDiary {
 public:
  // Books on days. Past this the oldest days are left out; the months still count them.
#if defined(CONFIG_IDF_TARGET_ESP32S3) && CONFIG_IDF_TARGET_ESP32S3
  static constexpr size_t MAX_ENTRIES = 800;
#else
  static constexpr size_t MAX_ENTRIES = 200;
#endif

  struct Date {
    int16_t year = 0;
    int8_t month = 0;  // 1 to 12
    int8_t day = 0;
    bool operator==(const Date& other) const { return key() == other.key(); }
    int32_t key() const { return year * 10000 + month * 100 + day; }
  };
  struct Entry {
    Date date;
    uint16_t book = 0;
    bool finished = false;
    uint32_t seconds = 0;
  };
  struct Month {
    int16_t year = 0;
    int8_t month = 0;
    uint16_t finished = 0;
    uint32_t seconds = 0;
  };

  // False when there is no memory for it.
  bool begin();
  // start is when the session began, in the reader's own time zone.
  void add(const struct tm& start, uint32_t seconds, const char* title, bool finished);

  size_t count() const { return used; }
  const Entry& entry(size_t index) const { return entries[index]; }
  const std::string& title(size_t index) const { return titles[entries[index].book]; }
  // Nothing for a month with no reading.
  const Month* month(int year, int month) const;

 private:
  int findBook(const char* title) const;
  void dropOldest();

  std::unique_ptr<Entry[]> entries;
  size_t used = 0;
  std::vector<std::string> titles;
  std::vector<Month> months;
};
