#include "CalendarScreen.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <I18n.h>

#include <algorithm>
#include <ctime>
#include <string>

#include "RecentBooksStore.h"
#include "components/UITheme.h"
#include "components/icons/weather.h"
#include "fontIds.h"
#include "sync/ReadingSessionLog.h"
#include "util/BookCovers.h"
#include "util/BookProgress.h"
#include "weather/Weather.h"

namespace calendarscreen {
namespace {

constexpr int SIDE = 32;
constexpr int ICON = 64;
constexpr int COVER_HEIGHT = 168;
constexpr int UPDATE_HOUR = 5;
constexpr uint32_t MIN_UPDATE_SECONDS = 3600;
constexpr int64_t FORECAST_SECONDS = 3 * 3600;

struct Today {
  tm local{};
  int64_t utc = 0;
  int64_t day = 0;  // days since 1970, here
};

bool now(Today& today) {
  today.utc = readingSessionLog::clockNow();
  if (today.utc <= 0) return false;
  const time_t at = static_cast<time_t>(today.utc);
  localtime_r(&at, &today.local);
  today.day = (today.utc + readingSessionLog::zoneMinutes(today.utc) * 60) / 86400;
  return true;
}

int daysInMonth(const int month, const int year) {
  if (month == 1) return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0 ? 29 : 28;
  return month == 3 || month == 5 || month == 8 || month == 10 ? 30 : 31;
}

// Returns the bottom.
int drawMonth(const GfxRenderer& renderer, const tm& today, int y) {
  constexpr StrId NAMES[] = {StrId::STR_DAY_SUN, StrId::STR_DAY_MON, StrId::STR_DAY_TUE, StrId::STR_DAY_WED,
                             StrId::STR_DAY_THU, StrId::STR_DAY_FRI, StrId::STR_DAY_SAT};
  const int cell = (renderer.getScreenWidth() - 2 * SIDE) / 7;
  const int left = (renderer.getScreenWidth() - 7 * cell) / 2;
  const int line = renderer.getLineHeight(UI_12_FONT_ID);
  const int row = line + 14;
  const auto centered = [&](const int font, const int column, const int top, const char* text, const bool black,
                            const EpdFontFamily::Style style) {
    renderer.drawText(font, left + column * cell + (cell - renderer.getTextWidth(font, text, style)) / 2, top, text,
                      black, style);
  };
  for (int i = 0; i < 7; ++i) centered(UI_10_FONT_ID, i, y, I18N.get(NAMES[i]), true, EpdFontFamily::REGULAR);
  y += renderer.getLineHeight(UI_10_FONT_ID) + 10;

  const int firstColumn = ((today.tm_wday - (today.tm_mday - 1)) % 7 + 7) % 7;
  const int days = daysInMonth(today.tm_mon, today.tm_year + 1900);
  int column = firstColumn;
  for (int day = 1; day <= days; ++day) {
    const bool isToday = day == today.tm_mday;
    if (isToday) renderer.fillRoundedRect(left + column * cell + 6, y - 5, cell - 12, line + 10, 8, Color::Black);
    centered(UI_12_FONT_ID, column, y, std::to_string(day).c_str(), !isToday,
             isToday ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
    if (++column == 7 && day < days) {
      column = 0;
      y += row;
    }
  }
  return y + row;
}

struct Kind {
  const uint8_t* icon;
  StrId name;
};

Kind kindOf(const int code) {
  if (code == 0) return {SunIcon, StrId::STR_WEATHER_SUNNY};
  if (code <= 2) return {CloudSunIcon, StrId::STR_WEATHER_PARTLY_CLOUDY};
  if (code == 3) return {CloudIcon, StrId::STR_WEATHER_CLOUDY};
  if (code <= 48) return {CloudFogIcon, StrId::STR_WEATHER_FOG};
  if (code <= 57) return {CloudDrizzleIcon, StrId::STR_WEATHER_DRIZZLE};
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return {CloudSnowIcon, StrId::STR_WEATHER_SNOW};
  if (code >= 95) return {CloudLightningIcon, StrId::STR_WEATHER_STORMS};
  return {CloudRainIcon, StrId::STR_WEATHER_RAIN};
}

void drawWeather(const GfxRenderer& renderer, const weather::Day& day, const int y) {
  const Kind kind = kindOf(day.code);
  renderer.drawIcon(kind.icon, SIDE, y, ICON);
  const int text = SIDE + ICON + 20;
  const std::string temperatures = std::to_string(day.high) + "° / " + std::to_string(day.low) + "°";
  renderer.drawText(NOTOSANS_16_FONT_ID, text, y - 2, temperatures.c_str(), true, EpdFontFamily::BOLD);
  std::string detail = I18N.get(kind.name);
  if (day.rain >= 20) detail += " · " + std::to_string(day.rain) + "%";
  renderer.drawText(UI_12_FONT_ID, text, y + ICON - renderer.getLineHeight(UI_12_FONT_ID) + 4, detail.c_str());
}

void drawBook(const GfxRenderer& renderer, const RecentBook& book, const int y, const int bottom) {
  const int height = std::min(COVER_HEIGHT, bottom - y);
  if (height < 80) return;
  int text = SIDE;
  if (book_covers::thumbState(book.path, COVER_HEIGHT) == book_covers::State::Missing) {
    book_covers::makeThumb(book.path, COVER_HEIGHT);
  }
  const std::string cover = book_covers::thumbTemplate(book.path);
  HalFile file;
  if (height == COVER_HEIGHT && !cover.empty() &&
      Storage.openFileForRead("CAL", UITheme::getCoverThumbPath(cover, COVER_HEIGHT), file)) {
    Bitmap bitmap(file);
    if (bitmap.parseHeaders() == BmpReaderError::Ok) {
      const int width = std::min(bitmap.getWidth(), renderer.getScreenWidth() / 3);
      BaseTheme::drawCoverThumbFill(renderer, bitmap, Rect{SIDE, y, width, COVER_HEIGHT});
      renderer.drawRect(SIDE, y, width, COVER_HEIGHT);
      text += width + 20;
    }
  }
  const int width = renderer.getScreenWidth() - SIDE - text;
  int line = y;
  for (const std::string& part :
       renderer.wrappedText(UI_12_FONT_ID, book.title.c_str(), width, 3, EpdFontFamily::BOLD)) {
    renderer.drawText(UI_12_FONT_ID, text, line, part.c_str(), true, EpdFontFamily::BOLD);
    line += renderer.getLineHeight(UI_12_FONT_ID);
  }
  renderer.drawText(UI_10_FONT_ID, text, line + 4,
                    renderer.truncatedText(UI_10_FONT_ID, book.author.c_str(), width).c_str());
  const int progress = loadBookProgress(book.path);
  if (progress < 0) return;
  const int bar = y + height - 8;
  renderer.drawText(UI_10_FONT_ID, text, bar - renderer.getLineHeight(UI_10_FONT_ID) - 4,
                    (std::to_string(progress) + "%").c_str());
  renderer.drawRect(text, bar, width, 8);
  renderer.fillRect(text, bar, width * std::min(progress, 100) / 100, 8);
}

}  // namespace

bool draw(const GfxRenderer& renderer) {
  Today today;
  if (!now(today)) return false;
  renderer.clearScreen();

  char text[32];
  int y = 44;
  strftime(text, sizeof(text), "%A", &today.local);
  renderer.drawText(NOTOSANS_18_FONT_ID, SIDE, y, text, true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(NOTOSANS_18_FONT_ID);
  strftime(text, sizeof(text), "%B ", &today.local);
  renderer.drawText(NOTOSANS_16_FONT_ID, SIDE, y, (text + std::to_string(today.local.tm_mday)).c_str());
  y += renderer.getLineHeight(NOTOSANS_16_FONT_ID) + 20;
  y = drawMonth(renderer, today.local, y) + 12;

  const weather::Forecast forecast = weather::load();
  if (const weather::Day* day = forecast.on(today.day)) {
    renderer.drawLine(SIDE, y, renderer.getScreenWidth() - SIDE, y);
    y += 20;
    drawWeather(renderer, *day, y);
    y += ICON + 20;
  }
  const auto& books = RECENT_BOOKS.getBooks();
  if (!books.empty()) {
    renderer.drawLine(SIDE, y, renderer.getScreenWidth() - SIDE, y);
    drawBook(renderer, books.front(), y + 20, renderer.getScreenHeight() - 24);
  }
  return true;
}

bool weatherIsOld() {
  Today today;
  if (!now(today)) return false;
  const weather::Forecast forecast = weather::load();
  return forecast.place.isSet() && (!forecast.on(today.day) || today.utc - forecast.fetchedAt > FORECAST_SECONDS ||
                                    today.utc < forecast.fetchedAt);
}

uint32_t secondsUntilUpdate() {
  Today today;
  if (!now(today)) return 0;
  const int passed = today.local.tm_hour * 3600 + today.local.tm_min * 60 + today.local.tm_sec;
  int left = UPDATE_HOUR * 3600 - passed;
  // The sleep timer runs a little fast or slow: waking just before the hour counts as that morning.
  if (left < static_cast<int>(MIN_UPDATE_SECONDS)) left += 86400;
  return static_cast<uint32_t>(left);
}

}  // namespace calendarscreen
