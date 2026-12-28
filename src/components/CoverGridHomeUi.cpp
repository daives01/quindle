#include "CoverGridHomeUi.h"

#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <utility>

#include "HomeMenuButton.h"
#include "MappedInputManager.h"
#include "NavBar.h"
#include "UITheme.h"
#include "activities/ActivityManager.h"
#include "icons/book.h"
#include "util/BookProgress.h"

namespace fui = freeink::ui;
namespace {
constexpr fui::ActionId SELECT = 1;
constexpr int16_t COVER_CELL_INSET = 6;
constexpr int16_t HEADER_HEIGHT = 64;
constexpr int16_t ICON_SIZE = 32;
// Use the last slot heights until the first layout of this visit.
std::array<int, 2> rememberedThumbHeights{};
}  // namespace

CoverGridHomeUi::CoverGridHomeUi(GfxRenderer& renderer)
    : UiAppHost(renderer), coverCache(renderer), renderer(renderer) {}

void CoverGridHomeUi::begin(const std::vector<RecentBook>& recent, bool continuing) {
  books = &recent;
  hasContinueReading = continuing;
  if (!recent.empty()) coverCache.begin();
  resetUi();
  app.on(SELECT, &CoverGridHomeUi::onAction, this);
  app.setScreen(&CoverGridHomeUi::screenFn, this);
  thumbHeights = rememberedThumbHeights;
  refreshCoverPaths();
  progress = hasContinueReading && !books->empty() ? loadBookProgress(books->front().path) : -1;
  if (progress >= 0) snprintf(progressText, sizeof(progressText), "%d%%", progress);
}

void CoverGridHomeUi::refreshCoverPaths() {
  coverCache.invalidate();
  for (size_t i = 0; i < books->size() && i < coverPaths.size(); ++i) refreshCoverPath(i);
}

void CoverGridHomeUi::refreshCoverPath(size_t index) {
  if (index >= books->size() || index >= coverPaths.size()) return;
  coverCache.invalidate(index);
  const int height = thumbHeights[index == 0 ? 0 : 1];
  coverPaths[index] = height > 0 ? UITheme::getCoverThumbPath((*books)[index].coverBmpPath, height) : std::string();
}

int CoverGridHomeUi::thumbHeightFor(const size_t index, const bool other) const {
  const int height = thumbHeights[(index == 0) != other ? 0 : 1];
  return height > 0 ? height : THUMB_HEIGHT;
}

bool CoverGridHomeUi::takeThumbHeightChanged() { return std::exchange(thumbHeightChanged, false); }

void CoverGridHomeUi::noteThumbHeights(const int currentHeight, const int recentHeight) {
  // The +8 surplus gives the paint clip a little bleed so the art's rightward
  // nudge never exposes the left edge.
  const std::array<int, 2> heights{std::max(1, currentHeight + 8), std::max(1, recentHeight + 8)};
  if (thumbHeights == heights) return;
  thumbHeights = heights;
  rememberedThumbHeights = heights;
  thumbHeightChanged = true;
  refreshCoverPaths();
}

void CoverGridHomeUi::onAction(const fui::ActionEvent& event, void* user) {
  auto& self = *static_cast<CoverGridHomeUi*>(user);
  self.pending = event.value;
  self.app.clearTapFlash();
}

int CoverGridHomeUi::selectedAction(const MappedInputManager& input) {
  pending = NO_ACTION;
  const auto touch = routeTouch(input);
  return touch.snap.touchReleased ? pending : NO_ACTION;
}

void CoverGridHomeUi::screenFn(UiScreen& screen, void* user) { static_cast<CoverGridHomeUi*>(user)->draw(screen); }

void CoverGridHomeUi::draw(UiScreen& screen) {
  coverCache.prepare();
  const auto& theme = screen.theme();
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true);
  // Sides clear the rounded corners like the header.
  const int side =
      std::max<int>(BoardConfig::ACTIVE.cornerRadius, UITheme::getInstance().getMetrics().headerSidePadding);
  const auto left = static_cast<int16_t>(std::max(safe.x, side));
  const auto right = static_cast<int16_t>(std::max(renderer.getScreenWidth() - safe.x - safe.width, side));
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(safe.y), right,
                                                static_cast<int16_t>(renderer.getScreenHeight() - safe.y - safe.height),
                                                left});
  screen.takeTop(HEADER_HEIGHT, 0);
  drawTabs(screen.takeBottom(navbar::HEIGHT, theme.spaceMd).y);
  if (books->empty()) {
    drawEmpty(screen);
  } else {
    // One large cover, a heading and one row of small covers. Both cover sizes
    // follow the width, then shrink together when the screen is short.
    const fui::Rect body = screen.body();
    const int heading = screen.target().lineHeight(theme.bodyText.font) + theme.spaceMd;
    const int wantedCurrent = body.width * 45 / 100 * 3 / 2;
    const int wantedRecent = (body.width - 2 * theme.spaceLg) / GRID_COLUMNS * 3 / 2 - 2 * COVER_CELL_INSET;
    const int room = std::max(2, body.height - heading - 2 * theme.spaceLg - 2 * COVER_CELL_INSET);
    const int wanted = wantedCurrent + wantedRecent;
    const int currentHeight = wanted > room ? wantedCurrent * room / wanted : wantedCurrent;
    const int recentHeight = wanted > room ? wantedRecent * room / wanted : wantedRecent;
    noteThumbHeights(currentHeight, recentHeight);
    drawCurrent(screen, screen.takeTop(static_cast<int16_t>(currentHeight), static_cast<int16_t>(2 * theme.spaceLg)));
    if (books->size() > 1) {
      auto title = theme.bodyText;
      title.bold = true;
      screen.target().text(screen.takeTop(static_cast<int16_t>(heading), 0), tr(STR_MENU_RECENT_BOOKS), title);
      drawRecents(screen, screen.body(), recentHeight);
    }
  }
  drawHeaderBand();
  drawMenuButton(screen);
}

void CoverGridHomeUi::drawHeaderBand() {
  // The same corner as on every other screen.
  const ThemeMetrics& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.batteryBarHeight}, nullptr);
}

void CoverGridHomeUi::drawMenuButton(UiScreen& screen) {
  homemenu::draw(renderer);
  if (selected == static_cast<int>(books->size()) + TAB_COUNT) {
    screen.target().fill(fui::Rect{static_cast<int16_t>(homemenu::centerX(renderer) - ICON_SIZE / 2),
                                   static_cast<int16_t>(homemenu::centerY() + ICON_SIZE / 2), ICON_SIZE, 2},
                         fui::Paint::solid(fui::Color::Black));
  }
}

void CoverGridHomeUi::drawEmpty(UiScreen& screen) {
  const auto& theme = screen.theme();
  const auto body = screen.body();
  auto title = theme.titleText;
  title.bold = true;
  title.align = fui::TextAlign::Center;
  const int16_t titleHeight = screen.target().lineHeight(title.font);
  const int16_t contentHeight = ICON_SIZE + theme.spaceLg + titleHeight;
  int16_t y = body.y + std::max(0, (body.height - contentHeight) / 2);
  renderer.drawIcon(BookIcon, body.x + (body.width - ICON_SIZE) / 2, y, ICON_SIZE);
  y += ICON_SIZE + theme.spaceLg;
  screen.target().text(fui::Rect{body.x, y, body.width, titleHeight}, tr(STR_NO_OPEN_BOOK), title);
}

void CoverGridHomeUi::drawCurrent(UiScreen& screen, fui::Rect rect) {
  const auto& theme = screen.theme();
  auto& target = screen.target();
  const auto& book = books->front();
  const auto ink = fui::Paint::solid(fui::Color::Black);
  const fui::Rect cover{rect.x, rect.y, static_cast<int16_t>(rect.height * 2 / 3), rect.height};
  paintFramedCover(target, cover, 0);
  screen.frame().hit(cover, SELECT, 0, fui::InputTouch);

  auto title = theme.titleText;
  title.bold = true;
  title.align = fui::TextAlign::Left;
  title.maxLines = 4;
  auto author = theme.smallText;
  author.maxLines = 2;
  auto small = theme.smallText;
  small.maxLines = 1;
  auto button = theme.bodyText;
  button.bold = true;
  button.align = fui::TextAlign::Center;
  button.color = fui::Color::White;

  const auto x = static_cast<int16_t>(cover.right() + theme.spaceLg + theme.spaceMd);
  const auto width = static_cast<int16_t>(rect.right() - x);
  const int16_t smallHeight = target.lineHeight(small.font);
  const auto buttonHeight = static_cast<int16_t>(target.lineHeight(button.font) + 2 * theme.spaceMd);
  constexpr int16_t BAR_HEIGHT = 8;
  const int16_t progressHeight = progress >= 0 ? BAR_HEIGHT + theme.spaceMd + smallHeight + theme.spaceLg : 0;
  // Long titles give up lines before anything leaves the cover's height.
  const int textRoom = rect.height - progressHeight - buttonHeight - theme.spaceLg;
  const int16_t authorHeight =
      book.author.empty()
          ? 0
          : static_cast<int16_t>(fui::measureWrappedText(target, book.author.c_str(), author, width).height);
  title.maxLines = static_cast<uint8_t>(
      std::clamp((textRoom - authorHeight - theme.spaceMd) / std::max<int>(1, target.lineHeight(title.font)), 1, 4));
  const auto titleHeight =
      static_cast<int16_t>(fui::measureWrappedText(target, book.title.c_str(), title, width).height);
  const int blockHeight = titleHeight + theme.spaceMd + authorHeight + theme.spaceLg + progressHeight + buttonHeight;
  auto y = static_cast<int16_t>(rect.y + std::max(0, (rect.height - blockHeight) / 2));
  // Not the empty space above and below: a tap that misses the menu button lands there.
  screen.frame().hit(fui::Rect{x, y, width, static_cast<int16_t>(blockHeight)}, SELECT, 0, fui::InputTouch);
  target.text(fui::Rect{x, y, width, titleHeight}, book.title.c_str(), title);
  y += titleHeight + theme.spaceMd;
  if (authorHeight > 0) target.text(fui::Rect{x, y, width, authorHeight}, book.author.c_str(), author);
  y += authorHeight + theme.spaceLg;
  if (progress >= 0) {
    target.stroke(fui::Rect{x, y, width, BAR_HEIGHT}, ink, 1, BAR_HEIGHT / 2);
    const auto filled = static_cast<int16_t>(width * std::min(progress, 100) / 100);
    if (filled > 0) target.fill(fui::Rect{x, y, filled, BAR_HEIGHT}, ink, BAR_HEIGHT / 2);
    y += BAR_HEIGHT + theme.spaceMd;
    target.text(fui::Rect{x, y, width, smallHeight}, progressText, small);
    y += smallHeight + theme.spaceLg;
  }
  const fui::Rect buttonRect{x, y, width, buttonHeight};
  target.fill(buttonRect, ink, 6);
  target.text(buttonRect.inset(fui::Insets{theme.spaceMd, 0, theme.spaceMd, 0}),
              hasContinueReading ? tr(STR_RESUME) : tr(STR_OPEN), button);

  if (selected == 0 && !BoardConfig::hasTouch()) {
    // Button boards only: a bar left of the cover marks the button cursor.
    target.fill(fui::Rect{static_cast<int16_t>(rect.x - 8), rect.y, 4, rect.height},
                fui::Paint::dither(fui::Color::LightGray));
  }
}

void CoverGridHomeUi::drawRecents(UiScreen& screen, fui::Rect rect, const int coverHeight) {
  // The outer covers line up with the current book's cover and the heading.
  rect.x -= COVER_CELL_INSET;
  rect.width += 2 * COVER_CELL_INSET;
  grid.gap = grid.rowGap = 0;
  grid.cellInset = fui::Insets{COVER_CELL_INSET, COVER_CELL_INSET, COVER_CELL_INSET, COVER_CELL_INSET};
  grid.coverSize = fui::Size{static_cast<int16_t>(std::max(1, coverHeight * 2 / 3)), static_cast<int16_t>(coverHeight)};
  grid.rowHeight = static_cast<int16_t>(coverHeight + 2 * COVER_CELL_INSET);
  rect.height = grid.rowHeight;
  grid.count = static_cast<uint16_t>(books->size() - 1);
  grid.columns = GRID_COLUMNS;
  grid.columnLayout = fui::CoverGridColumnLayout::SpaceBetween;
  grid.action = SELECT;
  grid.inputMask = fui::InputTouch;
  grid.selectedIndex = selected > 0 && selected < static_cast<int>(books->size()) ? selected - 1 : -1;
  grid.selectionIndicator = fui::CoverGridSelectionIndicator::CoverFrame;
  // Thick dithered ring sized for the small thumbs: 6px outside the cover,
  // 2px over its edge.
  grid.selectedCoverFrameGap = 6;
  grid.selectedCoverFrameWidth = 8;
  grid.cellStyles = screen.theme().listRow;
  grid.cellStyles.selected.background = fui::Paint::dither(fui::Color::LightGray);
  grid.cellStyles.selected.border = fui::Paint::dither(fui::Color::LightGray);
  grid.cellStyles.selected.foreground = fui::Paint::solid(fui::Color::Black);
  grid.cellStyles.active = grid.cellStyles.selected;
  grid.labelHeight = 0;
  grid.labelGap = 0;
  grid.scrollIndicator = false;
  grid.itemProvider = [](uint16_t index, void*) { return fui::coverGridItem(nullptr, index + 1); };
  grid.coverPainterUserData = this;
  grid.coverPainter = [](fui::DrawTarget& target, fui::Rect cover, const fui::CoverGridItem&, uint16_t index,
                         void* user) {
    return static_cast<CoverGridHomeUi*>(user)->paintFramedCover(target, cover, index + 1);
  };
  fui::coverGrid(screen.frame(), rect, grid);
}

void CoverGridHomeUi::drawTabs(const int top) {
  // Same order as HomeActivity::coverTabItem().
  constexpr NavTab CURSOR_TABS[] = {NavTab::Library, HAS_APPS ? NavTab::Apps : NavTab::Transfer, NavTab::Transfer};
  const int tab = selected - static_cast<int>(books->size());
  navbar::draw(renderer, top, NavTab::Home, tab >= 0 && tab < TAB_COUNT ? CURSOR_TABS[tab] : NavTab::None);
}

bool CoverGridHomeUi::paintFramedCover(fui::DrawTarget& target, fui::Rect rect, size_t index) {
  constexpr int16_t SHADOW_OFFSET = 2;
  const auto ink = fui::Paint::solid(fui::Color::Black);
  target.fill(fui::Rect{rect.right(), static_cast<int16_t>(rect.y + SHADOW_OFFSET), SHADOW_OFFSET, rect.height}, ink);
  target.fill(fui::Rect{static_cast<int16_t>(rect.x + SHADOW_OFFSET), rect.bottom(), rect.width, SHADOW_OFFSET}, ink);
  // The false spine draws inside the cover paint (HomeCoverCache), glued to
  // the art's left edge, so it stays aligned whatever each cover's margin is.
  const bool drawn = index < coverPaths.size() && coverCache.paint(rect, index, coverPaths[index]);
  return drawn;
}
