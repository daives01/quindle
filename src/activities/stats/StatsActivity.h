#pragma once

#include <memory>

#include "activities/Activity.h"
#include "stats/ReadingStats.h"

// Reading time, streak and finished books, from the reading session log.
class StatsActivity final : public Activity {
 public:
  StatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput) : Activity("Stats", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  void drawTile(int x, int y, int width, const std::string& value, const char* label) const;
  void drawWeek(int y, int height) const;

  std::unique_ptr<stats::ReadingStats> stats;
  int weekday = 0;  // today, Sunday is 0
};
