#include "TimezonePickerActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "util/Timezones.h"

namespace fui = freeink::ui;

TimezonePickerActivity::TimezonePickerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("TimezonePicker", renderer, mappedInput) {}

void TimezonePickerActivity::onEnter() {
  UiListActivity::onEnter();
  // Row 0 is Auto; the table follows.
  const size_t count = timezones::count();
  offsetLabels_.resize(count);
  rowItems_.resize(count + 1);
  rowItems_[0].label = tr(STR_CLOCK_DST_AUTO);
  rowItems_[0].value = SETTINGS.clockDetectedTimezone < count ? timezones::table()[SETTINGS.clockDetectedTimezone].name
                                                              : tr(STR_NOT_SET);
  rowItems_[0].actionValue = 0;
  for (size_t i = 0; i < count; i++) {
    char offset[12];
    timezones::formatOffset(static_cast<uint8_t>(i), offset, sizeof(offset));
    offsetLabels_[i] = offset;
    auto& row = rowItems_[i + 1];
    row.label = timezones::table()[i].name;
    row.value = offsetLabels_[i].c_str();
    row.actionValue = static_cast<int16_t>(i + 1);
  }
  // Open on the active zone rather than the top of a ~50-row list.
  nav.reset(SETTINGS.clockTimezone < count ? SETTINGS.clockTimezone + 1 : 0);
}

int TimezonePickerActivity::listCount() const { return static_cast<int>(timezones::count()) + 1; }

const char* TimezonePickerActivity::headerTitle() const { return tr(STR_TIMEZONE); }

void TimezonePickerActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  timezones::choose(index == 0 ? timezones::AUTOMATIC : static_cast<uint8_t>(index - 1));
  finish();
}

void TimezonePickerActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.items = rowItems_.data();
  props.count = static_cast<uint16_t>(rowItems_.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  props.labelText = screen.theme().smallText;
  props.labelText.maxLines = 1;
  syncListViewport(screen, props);
  screen.list(props);
}
