#include "ReadingStats.h"

#include <LibraryFormat.h>

#include <algorithm>
#include <numeric>

namespace stats {
namespace {

constexpr uint32_t STREAK_SECONDS = 60;    // opening a book is not a day of reading
constexpr uint16_t FINISHED = 9900;        // the back matter often stays unread
constexpr uint32_t PACE_SECONDS = 5 * 60;  // before this the pace is a guess
constexpr uint32_t PACE_PROGRESS = 100;
constexpr uint32_t MAX_SECONDS_LEFT = 200 * 3600;

}  // namespace

void ReadingStats::addDay(const int64_t day, const uint32_t seconds) {
  const int64_t ago = today - day;
  if (ago < DAYS) week[DAYS - 1 - ago] += seconds;

  if (day != runDay) {
    runDay = day;
    runDaySeconds = 0;
  }
  const uint32_t before = runDaySeconds;
  runDaySeconds += seconds;
  if (before < STREAK_SECONDS && runDaySeconds >= STREAK_SECONDS) {
    runLength = runEnd == day - 1 ? runLength + 1 : 1;
    runEnd = day;
  }
}

void ReadingStats::add(const Session& session, const bool article) {
  constexpr int64_t DAY = 86400;
  if (session.start <= 0 || session.start / DAY > today + 1 || session.seconds == 0 || session.seconds > 7 * DAY)
    return;
  const int64_t local = session.start + std::clamp(session.zoneMinutes, -720, 840) * 60;
  if (local < 0 || local / DAY > today) return;
  uint32_t remaining = session.seconds;
  uint32_t untilMidnight = DAY - local % DAY;
  for (int64_t day = local / DAY; remaining && day <= today; ++day) {
    const uint32_t seconds = std::min(remaining, untilMidnight);
    addDay(day, seconds);
    remaining -= seconds;
    untilMidnight = DAY;
  }

  if (article || session.path.empty()) return;
  lastPath = session.path;
  lastTitle = session.title;
  at = session.to;
  const uint64_t hash = library::clixPathHash(lastPath.data(), lastPath.size()) | 1ULL << 63;
  current = hash % books.size();
  while (books[current].hash && books[current].hash != hash) current = (current + 1) % books.size();
  Book& book = books[current];
  if (!book.hash) {
    if (tracked >= books.size() * 3 / 4) {
      overflow |= at >= FINISHED;
      return;
    }
    book.hash = hash;
    ++tracked;
  }
  // Longer jumps than pages turned in the time are skips, not reading.
  const uint32_t moved = session.to > session.from ? session.to - session.from : 0;
  if (moved > 0 && moved <= session.seconds * 10) {
    book.seconds += session.seconds;
    book.progress += moved;
  }
  if (at >= FINISHED && !book.finished) {
    book.finished = true;
    ++finished;
  }
}

uint32_t ReadingStats::secondsThisWeek() const { return std::accumulate(week.begin(), week.end(), uint32_t{0}); }

int ReadingStats::streak() const { return runEnd >= today - 1 ? runLength : 0; }

uint32_t ReadingStats::secondsLeft() const {
  if (at >= FINISHED) return 0;
  const Book& book = books[current];
  if (book.seconds < PACE_SECONDS || book.progress < PACE_PROGRESS) return 0;
  const uint64_t left = uint64_t{10000u - at} * book.seconds / book.progress;
  return left > MAX_SECONDS_LEFT ? 0 : static_cast<uint32_t>(left);
}

}  // namespace stats
