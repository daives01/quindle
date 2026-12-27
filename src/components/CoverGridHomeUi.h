#pragma once

#include <array>
#include <string>
#include <vector>

#include "HomeCoverCache.h"
#include "RecentBooksStore.h"
#include "UiAppHost.h"
#include "components/bars/tab-bar.h"
#include "components/media/cover-grid.h"

class CoverGridHomeUi final : public UiAppHost {
 public:
  static constexpr int THUMB_HEIGHT = 400;
  static constexpr int GRID_COLUMNS = 3;
  static constexpr int MAX_BOOKS = 1 + GRID_COLUMNS;
  static constexpr int MAX_MENU_ROWS = 3;
  static_assert(MAX_BOOKS <= HomeCoverCache::MAX_COVERS);
  // The menu row between Browse Files and Settings; NONE hides it.
  enum class SlotRow : uint8_t { NONE, PLUGINS, OPDS };
  // selectedAction() results from this value up are menu rows. Below it they are books, tabs, then the menu button.
  static constexpr int MENU_ROW_BASE = 100;
  static constexpr int NO_ACTION = -1;
  static constexpr int DISMISS_MENU = -2;

  explicit CoverGridHomeUi(GfxRenderer& renderer);
  void begin(const std::vector<RecentBook>& books, SlotRow slotRow, bool hasContinueReading);
  void refreshCoverPaths();
  void refreshCoverPath(size_t index);
  void setSelection(int selection) { selected = selection; }
  // The highlighted menu row, or -1 while the menu is closed.
  void setMenuRow(int row, bool showCursor) {
    menuRow = row;
    menuCursor = showCursor;
  }
  bool isMenuButton(int x, int y) const;
  int selectedAction(const MappedInputManager& input);
  // Exact generation height of a book's slot, recorded during draw.
  // Thumbs must be generated at the drawn size: rescaling a dithered 1-bit
  // image aliases badly.
  // other gives the size it has as a recent book, or for a recent book the large one.
  int thumbHeightFor(size_t index, bool other = false) const;
  bool takeThumbHeightChanged();

 private:
  static void screenFn(UiScreen& screen, void* user);
  static void onAction(const freeink::ui::ActionEvent& event, void* user);
  void draw(UiScreen& screen);
  void drawHeaderBand();
  void drawEmpty(UiScreen& screen);
  void drawCurrent(UiScreen& screen, freeink::ui::Rect rect);
  void drawRecents(UiScreen& screen, freeink::ui::Rect rect, int coverHeight);
  void drawTabs(UiScreen& screen, freeink::ui::Rect rect);
  void drawMenuButton(UiScreen& screen);
  void drawMenu(UiScreen& screen);
  freeink::ui::Rect menuButtonRect() const;
  // Nothing under the open menu takes taps.
  freeink::ui::ActionId selectAction() const;
  bool paintFramedCover(freeink::ui::DrawTarget& target, freeink::ui::Rect rect, size_t index);
  void noteThumbHeights(int currentHeight, int recentHeight);

  HomeCoverCache coverCache;
  GfxRenderer& renderer;
  const std::vector<RecentBook>* books = nullptr;
  std::array<std::string, MAX_BOOKS> coverPaths;
  // [0] is the current book's cover, [1] every recent cover.
  std::array<int, 2> thumbHeights{};
  bool thumbHeightChanged = false;
  int selected = 0;
  int pending = -1;
  int progress = -1;
  int menuRow = -1;
  bool menuCursor = false;
  SlotRow slotRow = SlotRow::NONE;
  bool hasContinueReading = false;
  char progressText[12]{};
  // Component styles and interaction tables stay off the render task's stack.
  freeink::ui::CoverGridProps grid;
  freeink::ui::TabBarProps tabs;
  std::array<freeink::ui::TabItem, 3> tabItems;
  std::array<const uint8_t*, 3> tabIcons{};  // parallel to tabItems
};
