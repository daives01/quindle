#include "ReadingStats.h"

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

void ReadingStats::add(const Session& session, const bool article) {
  const int64_t day = (session.start + session.zoneMinutes * 60) / 86400;
  if (day > today || session.start <= 0) return;
  const int64_t ago = today - day;
  if (ago < DAYS) week[DAYS - 1 - ago] += session.seconds;

  if (day != runDay) {
    runDay = day;
    runDaySeconds = 0;
  }
  const uint32_t before = runDaySeconds;
  runDaySeconds += session.seconds;
  if (before < STREAK_SECONDS && runDaySeconds >= STREAK_SECONDS) {
    runLength = runEnd == day - 1 ? runLength + 1 : 1;
    runEnd = day;
  }

  if (article || session.path.empty()) return;
  auto book = std::find_if(books.begin(), books.end(), [&](const Book& b) { return b.path == session.path; });
  if (book == books.end()) {
    books.push_back({});
    book = books.end() - 1;
    book->path = session.path;
  }
  book->title = session.title;
  // Longer jumps than pages turned in the time are skips, not reading.
  const uint32_t moved = session.to > session.from ? session.to - session.from : 0;
  if (moved > 0 && moved <= session.seconds * 10) {
    book->seconds += session.seconds;
    book->progress += moved;
  }
  book->at = session.to;
  if (session.to >= FINISHED && !book->finished) {
    book->finished = true;
    finishedTitles.push_back(session.title);
  }
  current = *book;
}

uint32_t ReadingStats::secondsThisWeek() const { return std::accumulate(week.begin(), week.end(), uint32_t{0}); }

int ReadingStats::streak() const { return runEnd >= today - 1 ? runLength : 0; }

uint32_t ReadingStats::secondsLeft() const {
  if (current.at >= FINISHED || current.seconds < PACE_SECONDS || current.progress < PACE_PROGRESS) return 0;
  const uint64_t left = uint64_t{10000u - current.at} * current.seconds / current.progress;
  return left > MAX_SECONDS_LEFT ? 0 : static_cast<uint32_t>(left);
}

}  // namespace stats
