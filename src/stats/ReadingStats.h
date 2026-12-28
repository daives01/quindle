#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace stats {

struct Session {
  int64_t start = 0;  // UTC seconds
  int zoneMinutes = 0;
  uint32_t seconds = 0;
  uint16_t from = 0;  // progress through the book, 0 to 10000
  uint16_t to = 0;
  std::string_view path;
  std::string_view title;
};

// Adds up reading sessions, fed oldest first.
class ReadingStats {
 public:
  static constexpr int DAYS = 7;

  // Days since 1970 where the reader is now.
  explicit ReadingStats(int64_t today) : today(today) {}

  void add(const Session& session, bool article);

  // The last seven days, today last.
  const std::array<uint32_t, DAYS>& days() const { return week; }
  uint32_t secondsToday() const { return week.back(); }
  uint32_t secondsThisWeek() const;
  // Days in a row with some reading. A day without reading yet does not end it.
  int streak() const;
  size_t finishedCount() const { return finished; }
  bool limited() const { return overflow; }
  // The book read last, and the time left in it at the pace so far; 0 when unknown.
  const std::string& currentTitle() const { return lastTitle; }
  const std::string& currentPath() const { return lastPath; }
  uint32_t secondsLeft() const;

 private:
  struct Book {
    uint64_t hash = 0;
    uint32_t seconds = 0;   // spent moving forward
    uint32_t progress = 0;  // made in that time
    bool finished = false;
  };

  void addDay(int64_t day, uint32_t seconds);

  int64_t today;
  std::array<uint32_t, DAYS> week{};
  int64_t runEnd = -1;  // the last day of the latest run of reading days
  int runLength = 0;
  uint32_t runDaySeconds = 0;
  int64_t runDay = -1;
  // ReadingStats is allocated fallibly off the task stack. Leave headroom for probing.
  std::array<Book, 4096> books{};
  size_t tracked = 0;
  size_t current = 0;
  size_t finished = 0;
  bool overflow = false;
  std::string lastPath;
  std::string lastTitle;
  uint16_t at = 0;
};

}  // namespace stats
