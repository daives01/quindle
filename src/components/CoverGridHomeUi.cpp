#include "CoverGridHomeUi.h"

#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <utility>

#include "MappedInputManager.h"
#include "UITheme.h"
#include "activities/ActivityManager.h"
#include "icons/apps.h"
#include "icons/blocks.h"
#include "icons/book.h"
#include "icons/folder.h"
#include "icons/library.h"
#include "icons/menu.h"
#include "icons/settings2.h"
#include "icons/transfer.h"
#include "util/BookProgress.h"

namespace fui = freeink::ui;
namespace {
constexpr fui::ActionId SELECT = 1;
constexpr int16_t COVER_CELL_INSET = 6;
constexpr int16_t HEADER_HEIGHT = 64;
constexpr int16_t TAB_BAR_HEIGHT = 96;
constexpr int16_t ICON_SIZE = 32;
constexpr int16_t MENU_WIDTH = 270;
constexpr int16_t MENU_ROW_HEIGHT = 76;
// The slot heights from the last Home visit, so the first draw of the next one
// already has the cover paths instead of drawing twice.
std::array<int, 2> rememberedThumbHeights{};
}  // namespace

CoverGridHomeUi::CoverGridHomeUi(GfxRenderer& renderer)
    : UiAppHost(renderer), coverCache(renderer), renderer(renderer) {}

void CoverGridHomeUi::begin(const std::vector<RecentBook>& recent, const SlotRow slot, bool continuing) {
  books = &recent;
  slotRow = slot;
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
  if (!touch.snap.touchReleased) return NO_ACTION;
  return pending == NO_ACTION && menuRow >= 0 ? DISMISS_MENU : pending;
}

void CoverGridHomeUi::screenFn(UiScreen& screen, void* user) { static_cast<CoverGridHomeUi*>(user)->draw(screen); }

fui::ActionId CoverGridHomeUi::selectAction() const { return menuRow >= 0 ? fui::NO_ACTION : SELECT; }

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
  drawTabs(screen, screen.takeBottom(TAB_BAR_HEIGHT, theme.spaceMd));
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
  if (menuRow >= 0) drawMenu(screen);
}

fui::Rect CoverGridHomeUi::menuButtonRect() const {
  const Rect content = UITheme::getInstance().getContentArea(renderer);
  return fui::Rect{static_cast<int16_t>(content.x + content.width - HEADER_HEIGHT), static_cast<int16_t>(content.y),
                   HEADER_HEIGHT, HEADER_HEIGHT};
}

bool CoverGridHomeUi::isMenuButton(const int x, const int y) const {
  const fui::Rect rect = menuButtonRect();
  return x >= rect.x && y < rect.bottom();
}

void CoverGridHomeUi::drawHeaderBand() {
  // Clock and battery share the menu icon's center line; the battery sits right beside the icon.
  const ThemeMetrics& metrics = UITheme::getInstance().getMetrics();
  const fui::Rect button = menuButtonRect();
  const int centerY = button.y + button.height / 2;
  const int statusOffset = BaseTheme::HEADER_STATUS_TOP - metrics.topPadding + BaseTheme::HEADER_STATUS_HEIGHT / 2;
  GUI.drawHeader(renderer,
                 Rect{0, centerY - statusOffset, button.x + (button.width - ICON_SIZE) / 2, metrics.batteryBarHeight},
                 nullptr);
}

void CoverGridHomeUi::drawMenuButton(UiScreen& screen) {
  const fui::Rect rect = menuButtonRect();
  const auto value = static_cast<int16_t>(books->size() + tabs.count);
  if (menuRow < 0) screen.frame().hit(rect, SELECT, value, fui::InputTouch);
  renderer.drawIcon(MenuIcon, rect.x + (rect.width - ICON_SIZE) / 2, rect.y + (rect.height - ICON_SIZE) / 2, ICON_SIZE);
  if (selected == value) {
    screen.target().fill(fui::Rect{static_cast<int16_t>(rect.x + 14), static_cast<int16_t>(rect.bottom() - 10),
                                   static_cast<int16_t>(rect.width - 28), 2},
                         fui::Paint::solid(fui::Color::Black));
  }
}

void CoverGridHomeUi::drawMenu(UiScreen& screen) {
  struct Row {
    const uint8_t* icon;
    const char* label;
  };
  std::array<Row, MAX_MENU_ROWS> rows;
  int count = 0;
  // Same order as HomeActivity::menuRowItem().
  rows[count++] = {FolderIcon, tr(STR_BROWSE_FILES)};
  if (slotRow == SlotRow::PLUGINS) rows[count++] = {BlocksIcon, tr(STR_PLUGINS)};
  if (slotRow == SlotRow::OPDS) rows[count++] = {BookIcon, tr(STR_OPDS_BROWSER)};
  rows[count++] = {Settings2Icon, tr(STR_SETTINGS_TITLE)};

  constexpr uint8_t RADIUS = 12;
  constexpr int16_t PADDING = 18;
  auto& target = screen.target();
  const auto ink = fui::Paint::solid(fui::Color::Black);
  const fui::Rect button = menuButtonRect();
  const fui::Rect panel{static_cast<int16_t>(button.right() - MENU_WIDTH - 12), button.bottom(), MENU_WIDTH,
                        static_cast<int16_t>(count * MENU_ROW_HEIGHT)};
  target.fill(panel.inset(fui::Insets{-4, -4, -4, -4}), fui::Paint::solid(fui::Color::White), RADIUS + 4);
  auto text = screen.theme().bodyText;
  text.maxLines = 1;
  const int16_t lineHeight = target.lineHeight(text.font);
  for (int i = 0; i < count; ++i) {
    const fui::Rect row{panel.x, static_cast<int16_t>(panel.y + i * MENU_ROW_HEIGHT), panel.width, MENU_ROW_HEIGHT};
    if (i == menuRow && menuCursor) {
      target.fill(row.inset(fui::Insets{4, 4, 4, 4}), fui::Paint::dither(fui::Color::LightGray), RADIUS - 4);
    }
    if (i > 0) target.fill(fui::Rect{row.x, row.y, row.width, 1}, ink);
    renderer.drawIcon(rows[i].icon, row.x + PADDING, row.y + (row.height - ICON_SIZE) / 2, ICON_SIZE);
    const auto textX = static_cast<int16_t>(row.x + PADDING + ICON_SIZE + screen.theme().spaceLg);
    target.text(fui::Rect{textX, static_cast<int16_t>(row.y + (row.height - lineHeight) / 2),
                          static_cast<int16_t>(row.right() - PADDING - textX), lineHeight},
                rows[i].label, text);
    screen.frame().hit(row, SELECT, static_cast<int16_t>(MENU_ROW_BASE + i), fui::InputTouch);
  }
  target.stroke(panel, ink, 2, RADIUS);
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
  screen.frame().hit(rect, selectAction(), 0, fui::InputTouch);
  const fui::Rect cover{rect.x, rect.y, static_cast<int16_t>(rect.height * 2 / 3), rect.height};
  paintFramedCover(target, cover, 0);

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
  grid.action = selectAction();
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

void CoverGridHomeUi::drawTabs(UiScreen& screen, fui::Rect rect) {
  int count = 0;
  const auto addTab = [this, &count](const uint8_t* icon, const char* label) {
    auto& tab = tabItems[count];
    tab.value = static_cast<int16_t>(books->size() + count);
    tab.selected = selected == tab.value;
    tab.label = label;
    tabIcons[count++] = icon;
  };
  // Same order as HomeActivity::tabItem().
  addTab(LibraryIcon, tr(STR_LIBRARY));
  if (HAS_APPS) addTab(AppsIcon, tr(STR_APPS));
  addTab(TransferIcon, tr(STR_TRANSFER));
  tabs.tabs = tabItems.data();
  tabs.count = static_cast<uint8_t>(count);
  tabs.action = selectAction();
  tabs.inputMask = fui::InputTouch;
  tabs.text = screen.theme().bodyText;
  tabs.text.align = fui::TextAlign::Center;
  tabs.iconSize = ICON_SIZE;
  tabs.iconPainterUserData = this;
  tabs.iconPainter = [](fui::DrawTarget&, fui::Rect iconRect, const fui::TabItem& tab, uint8_t, void* user) {
    const auto& self = *static_cast<CoverGridHomeUi*>(user);
    const uint8_t* bitmap = self.tabIcons[tab.value - static_cast<int>(self.books->size())];
    self.renderer.drawIcon(bitmap, iconRect.x, iconRect.y, iconRect.width);
    return true;
  };
  // No pill fill; the underline marks the selected tab.
  tabs.tabStyles.explicitlySet = true;
  tabs.selectedUnderline = 2;
  screen.target().fill(fui::Rect{0, rect.y, static_cast<int16_t>(renderer.getScreenWidth()), 2},
                       fui::Paint::solid(fui::Color::Black));
  fui::tabBar(screen.frame(), rect, tabs);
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
