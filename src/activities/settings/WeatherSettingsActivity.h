#pragma once

#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"
#include "util/BackgroundTask.h"
#include "weather/Weather.h"

// Chooses the town whose weather the calendar sleep screen shows.
class WeatherSettingsActivity final : public UiListActivity {
 public:
  WeatherSettingsActivity(GfxRenderer& renderer, MappedInputManager& input);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&& lock) override;
  bool preventAutoSleep() override { return worker.running(); }

 private:
  enum class Job { None, Find, Fetch };

  // Lists the towns found while one has to be chosen.
  int listCount() const override { return found.empty() ? (place.isSet() ? 2 : 1) : static_cast<int>(found.size()); }
  const char* headerTitle() const override { return found.empty() ? tr(STR_WEATHER) : tr(STR_WEATHER_TOWN); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleCustomInput() override;
  void onBackButton() override;

  void typeTown();
  void connect();
  void start(Job next);
  void finished();
  void choose(int index);
  void message(StrId text);

  weather::Place place;
  std::string town;
  std::vector<weather::Place> results;  // written by the worker
  std::vector<weather::Place> found;
  std::vector<freeink::ui::ListItem> rows;
  OptionPopup popup;
  Job job = Job::None;
  bool ok = false;

  BackgroundTask worker;  // last: it stops before anything it uses goes away
};
