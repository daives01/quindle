#include "WeatherSettingsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <utility>

#include "MappedInputManager.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "sync/ReadingSessionLog.h"

namespace fui = freeink::ui;

WeatherSettingsActivity::WeatherSettingsActivity(GfxRenderer& renderer, MappedInputManager& input)
    : UiListActivity("WeatherSettings", renderer, input) {}

void WeatherSettingsActivity::onEnter() {
  place = weather::load().place;
  UiListActivity::onEnter();
}

void WeatherSettingsActivity::onExit() {
  worker.stop();
  UiListActivity::onExit();
  if (WiFi.getMode() == WIFI_MODE_NULL) return;
  WiFi.disconnect(false);
  delay(30);
  WiFi.mode(WIFI_OFF);
}

void WeatherSettingsActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount() || popup.isActive() || job != Job::None) return;
  app.clearTapFlash();
  nav.selected = index;
  if (!found.empty()) return choose(index);
  if (index == 0) return typeTown();
  RenderLock lock(*this);
  if (!weather::setPlace({})) return message(StrId::STR_CARD_WRITE_ERROR);
  closeRouting();
  place = {};
  nav.reset();
  requestUpdate();
}

void WeatherSettingsActivity::typeTown() {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_WEATHER_TOWN), town, 80);
  if (!keyboard) return LOG_ERR("WEATHER", "OOM: keyboard");
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& answer) {
    if (answer.isCancelled) return;
    town = std::get<KeyboardResult>(answer.data).text;
    if (!town.empty()) connect();
  });
}

void WeatherSettingsActivity::connect() {
  if (WiFi.status() == WL_CONNECTED) return start(Job::Find);
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) return LOG_ERR("WEATHER", "OOM: Wi-Fi selection");
  startActivityForResult(std::move(wifi), [this](const ActivityResult& answer) {
    if (!answer.isCancelled) start(Job::Find);
  });
}

void WeatherSettingsActivity::start(const Job next) {
  RenderLock lock(*this);
  closeRouting();
  job = next;
  const bool started = worker.start([this] {
    const auto cancelled = [this] { return worker.cancelled(); };
    ok = job == Job::Find ? weather::find(town, results, cancelled)
                          : weather::refresh(readingSessionLog::clockNow(), cancelled);
  });
  if (!started) {
    job = Job::None;
    return message(StrId::STR_MEMORY_ERROR);
  }
  requestUpdate();
}

void WeatherSettingsActivity::finished() {
  RenderLock lock(*this);
  const Job done = std::exchange(job, Job::None);
  requestUpdate();
  // The place is kept; the forecast is fetched again on the next sleep.
  if (!ok) return message(StrId::STR_CONNECTION_FAILED);
  if (done == Job::Fetch) return;
  if (results.empty()) return message(StrId::STR_WEATHER_NOT_FOUND);
  closeRouting();
  found = std::move(results);
  nav.reset();
}

void WeatherSettingsActivity::choose(const int index) {
  const weather::Place chosen = found[index];
  onBackButton();
  const bool saved = weather::setPlace(chosen);
  {
    RenderLock lock(*this);
    if (!saved) return message(StrId::STR_CARD_WRITE_ERROR);
    place = chosen;
  }
  start(Job::Fetch);
}

void WeatherSettingsActivity::onBackButton() {
  if (found.empty()) return finish();
  RenderLock lock(*this);
  closeRouting();
  found.clear();
  nav.reset();
  requestUpdate();
}

void WeatherSettingsActivity::message(const StrId text) {
  const char* options[] = {tr(STR_OK_BUTTON)};
  popup.showMessage("", I18N.get(text), options, 1, 0, [](int) {});
  requestUpdate();
}

void WeatherSettingsActivity::loop() {
  if (job == Job::None) return UiListActivity::loop();
  if (!worker.running()) finished();
}

bool WeatherSettingsActivity::handleCustomInput() {
  return popup.handleInput(mappedInput, [this] { requestUpdate(); });
}

void WeatherSettingsActivity::render(RenderLock&& lock) {
  if (popup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

void WeatherSettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  if (job != Job::None) {
    screen.centeredText(tr(STR_LOADING), screen.theme().bodyText);
    return;
  }
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  rows.assign(listCount(), {});
  if (found.empty()) {
    rows[0].label = tr(STR_WEATHER_TOWN);
    rows[0].value = place.name.c_str();
    if (place.isSet()) rows[1].label = tr(STR_REMOVE);
  } else {
    for (size_t i = 0; i < found.size(); ++i) {
      rows[i].label = found[i].name.c_str();
      rows[i].subtitle = found[i].region.c_str();
    }
  }
  for (int i = 0; i < listCount(); ++i) rows[i].actionValue = static_cast<int16_t>(i);
  fui::ListProps props;
  props.items = rows.data();
  props.count = listCount();
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}
