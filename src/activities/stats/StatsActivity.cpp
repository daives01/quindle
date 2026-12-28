#include "StatsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "news/NewsStore.h"
#include "sync/ReadingSessionLog.h"

namespace {

constexpr int SIDE = 24;
constexpr int GAP = 12;
constexpr int TILE_HEIGHT = 92;
constexpr int CHART_HEIGHT = 210;

std::string duration(const uint32_t seconds) {
  const uint32_t minutes = (seconds + 30) / 60;
  if (minutes < 60) return std::to_string(minutes) + tr(STR_STATS_MIN);
  std::string text = std::to_string(minutes / 60) + tr(STR_STATS_HOUR);
  if (minutes % 60 && minutes < 600) text += " " + std::to_string(minutes % 60) + tr(STR_STATS_MIN);
  return text;
}

}  // namespace

void StatsActivity::onEnter() {
  Activity::onEnter();
  const int64_t now = readingSessionLog::clockNow();
  const int64_t today = (now + readingSessionLog::zoneMinutes(now) * 60) / 86400;
  weekday = static_cast<int>((today + 4) % 7);  // 1970 began on a Thursday
  stats = makeUniqueNoThrow<stats::ReadingStats>(today);
  if (!stats) {
    LOG_ERR("STATS", "OOM: reading stats");
    return finish();
  }
  readingSessionLog::forEach([this](const readingSessionLog::Entry& entry) {
    stats->add({entry.start, entry.zoneMinutes, entry.seconds, entry.from, entry.to, entry.path, entry.title},
               news::isArticle(entry.path));
  });
  requestUpdate();
}

void StatsActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) finish();
}

void StatsActivity::drawTile(const int x, const int y, const int width, const std::string& value,
                             const char* label) const {
  renderer.drawText(NOTOSANS_18_FONT_ID, x, y,
                    renderer.truncatedText(NOTOSANS_18_FONT_ID, value.c_str(), width).c_str(), true,
                    EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID, x, y + renderer.getLineHeight(NOTOSANS_18_FONT_ID), label);
}

void StatsActivity::drawWeek(const int y, const int height) const {
  const auto& days = stats->days();
  const uint32_t most = std::max<uint32_t>(*std::max_element(days.begin(), days.end()), 15 * 60);
  const int slot = (renderer.getScreenWidth() - 2 * SIDE) / stats::ReadingStats::DAYS;
  const int line = renderer.getLineHeight(UI_10_FONT_ID);
  const int base = y + height - line - 6;
  const int tallest = base - y - line;
  constexpr int BAR = 36;
  constexpr StrId NAMES[] = {StrId::STR_DAY_SUN, StrId::STR_DAY_MON, StrId::STR_DAY_TUE, StrId::STR_DAY_WED,
                             StrId::STR_DAY_THU, StrId::STR_DAY_FRI, StrId::STR_DAY_SAT};
  for (int i = 0; i < stats::ReadingStats::DAYS; ++i) {
    const int center = SIDE + slot * i + slot / 2;
    const bool today = i == stats::ReadingStats::DAYS - 1;
    const auto style = today ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const auto centered = [&](const int top, const char* text) {
      renderer.drawText(UI_10_FONT_ID, center - renderer.getTextWidth(UI_10_FONT_ID, text, style) / 2, top, text, true,
                        style);
    };
    if (days[i] > 0) {
      const int bar = std::max(3, static_cast<int>(uint64_t{days[i]} * tallest / most));
      if (today) {
        renderer.fillRect(center - BAR / 2, base - bar, BAR, bar);
      } else {
        renderer.fillRectDither(center - BAR / 2, base - bar, BAR, bar, Color::DarkGray);
      }
      centered(base - bar - line, std::to_string((days[i] + 30) / 60).c_str());
    }
    centered(base + 6, I18N.get(NAMES[(weekday + 1 + i) % 7]));
  }
  renderer.drawLine(SIDE, base, renderer.getScreenWidth() - SIDE, base);
}

void StatsActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, tr(STR_STATS));

  const int column = (width - 2 * SIDE - GAP) / 2;
  const int right = SIDE + column + GAP;
  int y = metrics.topPadding + metrics.headerHeight + 20;
  drawTile(SIDE, y, column, duration(stats->secondsToday()), tr(STR_STATS_TODAY));
  drawTile(right, y, column, duration(stats->secondsThisWeek()), tr(STR_STATS_WEEK));
  y += TILE_HEIGHT;
  const int streak = stats->streak();
  drawTile(SIDE, y, column, std::to_string(streak) + " " + (streak == 1 ? tr(STR_STATS_DAY) : tr(STR_STATS_DAYS)),
           tr(STR_STATS_STREAK));
  drawTile(right, y, column, std::to_string(stats->finishedCount()) + (stats->limited() ? "+" : ""),
           tr(STR_STATS_FINISHED));
  y += TILE_HEIGHT + 8;
  drawWeek(y, CHART_HEIGHT);
  y += CHART_HEIGHT + 28;

  if (!stats->currentTitle().empty()) {
    const int text = width - 2 * SIDE;
    for (const std::string& line :
         renderer.wrappedText(UI_12_FONT_ID, stats->currentTitle().c_str(), text, 2, EpdFontFamily::BOLD)) {
      renderer.drawText(UI_12_FONT_ID, SIDE, y, line.c_str(), true, EpdFontFamily::BOLD);
      y += renderer.getLineHeight(UI_12_FONT_ID);
    }
    if (const uint32_t left = stats->secondsLeft()) {
      char buffer[64];
      snprintf(buffer, sizeof(buffer), tr(STR_STATS_LEFT), duration(left).c_str());
      renderer.drawText(UI_10_FONT_ID, SIDE, y + 4, buffer);
    }
  }

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
