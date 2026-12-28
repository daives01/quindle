#include "HomeMenuActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "activities/ActivityManager.h"
#include "components/HomeMenuButton.h"
#include "components/icons/book.h"
#include "components/icons/folder.h"
#include "components/icons/settings2.h"

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId SELECT = 1;
constexpr int16_t ICON_SIZE = 32;
constexpr int16_t WIDTH = 270;
constexpr int16_t ROW_HEIGHT = 76;
}  // namespace

HomeMenuActivity::HomeMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const bool showCursor)
    : Activity("HomeMenu", renderer, mappedInput), UiAppHost(renderer), showCursor(showCursor) {}

void HomeMenuActivity::onEnter() {
  Activity::onEnter();
  rowCount = 0;
  rows[rowCount++] = Row::Files;
  if (OPDS_STORE.hasServers()) rows[rowCount++] = Row::Opds;
  rows[rowCount++] = Row::Settings;
  resetUi();
  app.on(
      SELECT,
      [](const fui::ActionEvent& event, void* user) { static_cast<HomeMenuActivity*>(user)->tapped = event.value; },
      this);
  app.setScreen([](UiScreen& screen, void* user) { static_cast<HomeMenuActivity*>(user)->draw(screen); }, this);
  requestUpdate();
}

bool HomeMenuActivity::handleHomeGesture() {
  finish();
  return true;
}

void HomeMenuActivity::open(const int index) {
  switch (rows[index]) {
    case Row::Files:
      activityManager.goToFileBrowser();
      break;
    case Row::Opds:
      activityManager.goToBrowser();
      break;
    case Row::Settings:
      activityManager.goToSettings();
      break;
  }
}

void HomeMenuActivity::moveTo(const int index) {
  {
    RenderLock lock(*this);
    selected = index;
    showCursor = true;
  }
  requestUpdate();
}

void HomeMenuActivity::loop() {
  if (!drawn) return;
  tapped = -1;
  const auto touch = routeTouch(mappedInput);
  if (tapped >= 0 && tapped < rowCount) {
    haptic_feedback::touchAction();
    open(tapped);
    return;
  }
  if (touch.snap.touchReleased || mappedInput.wasReleased(MappedInputManager::Button::Back) ||
      mappedInput.wasSwipe() != MappedInputManager::SwipeDir::None) {
    finish();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    open(selected);
    return;
  }
  buttonNavigator.onNext([this] { moveTo(ButtonNavigator::nextIndex(selected, rowCount)); });
  buttonNavigator.onPrevious([this] { moveTo(ButtonNavigator::previousIndex(selected, rowCount)); });
}

void HomeMenuActivity::draw(UiScreen& screen) {
  constexpr uint8_t RADIUS = 12;
  constexpr int16_t PADDING = 18;
  auto& target = screen.target();
  const auto ink = fui::Paint::solid(fui::Color::Black);
  const int right = homemenu::centerX(renderer) + homemenu::ICON_SIZE / 2;
  const int top = homemenu::centerY() + homemenu::ICON_SIZE / 2 + 12;
  const fui::Rect panel{static_cast<int16_t>(right - WIDTH), static_cast<int16_t>(top), WIDTH,
                        static_cast<int16_t>(rowCount * ROW_HEIGHT)};
  target.fill(panel.inset(fui::Insets{-4, -4, -4, -4}), fui::Paint::solid(fui::Color::White), RADIUS + 4);
  auto text = screen.theme().bodyText;
  text.maxLines = 1;
  const int16_t lineHeight = target.lineHeight(text.font);
  for (int i = 0; i < rowCount; ++i) {
    const fui::Rect row{panel.x, static_cast<int16_t>(panel.y + i * ROW_HEIGHT), panel.width, ROW_HEIGHT};
    if (i == selected && showCursor) {
      target.fill(row.inset(fui::Insets{4, 4, 4, 4}), fui::Paint::dither(fui::Color::LightGray), RADIUS - 4);
    }
    if (i > 0) target.fill(fui::Rect{row.x, row.y, row.width, 1}, ink);
    const uint8_t* icon = rows[i] == Row::Files ? FolderIcon : rows[i] == Row::Opds ? BookIcon : Settings2Icon;
    const char* label = rows[i] == Row::Files  ? tr(STR_BROWSE_FILES)
                        : rows[i] == Row::Opds ? tr(STR_OPDS_BROWSER)
                                               : tr(STR_SETTINGS_TITLE);
    renderer.drawIcon(icon, row.x + PADDING, row.y + (row.height - ICON_SIZE) / 2, ICON_SIZE);
    const auto textX = static_cast<int16_t>(row.x + PADDING + ICON_SIZE + screen.theme().spaceLg);
    target.text(fui::Rect{textX, static_cast<int16_t>(row.y + (row.height - lineHeight) / 2),
                          static_cast<int16_t>(row.right() - PADDING - textX), lineHeight},
                label, text);
    screen.frame().hit(row, SELECT, static_cast<int16_t>(i), fui::InputTouch);
  }
  target.stroke(panel, ink, 2, RADIUS);
}

void HomeMenuActivity::render(RenderLock&&) {
  if (!drawn) renderer.waitRefreshComplete();  // the screen below may still be refreshing from this frame
  renderUi();
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  drawn = true;
}
