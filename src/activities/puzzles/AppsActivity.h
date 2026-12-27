#pragma once
#ifdef READER_PUZZLES
#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "AppIcon.h"
#include "BuiltinApps.h"
#include "activities/Activity.h"
#include "components/UiAppHost.h"
#include "util/ButtonNavigator.h"

// Pages of the built-in apps, the Lua files in /Apps marked as apps, and the other Lua files, which are games. Tabs
// show all of them or one kind. The last tile, "Add apps", opens file transfer. Holding a Lua app offers to delete it.
class AppsActivity final : public Activity, private UiAppHost {
 public:
  static constexpr char DIRECTORY[] = "/Apps";
  // openFile is an app to continue right away.
  AppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string openFile = {})
      : Activity("Apps", renderer, mappedInput), UiAppHost(renderer), openFile(std::move(openFile)) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  NavTab navTab() const override { return NavTab::Apps; }

  // Whether a file name in /Apps is an app: a short plain ASCII stem and ".lua".
  static bool isAppFile(std::string_view name);
  // Creates /Apps with the bundled apps when it is missing, so apps the user removed stay removed.
  static void ensureFolder();

 private:
  static constexpr size_t MAX_APPS = 64;
  static constexpr int MAX_PAGE_TILES = 24;

  enum class Filter : uint8_t { All, Apps, Games };
  static constexpr int FILTERS = 3;
  static constexpr int TABS = -1;  // the place of the tabs, for the buttons

  // The rows of a page follow the screen.
  struct Layout {
    freeink::ui::Rect body;
    int columns = 1;
    int rows = 1;
    int16_t rowHeight = 0;
  };

  static void screenFn(UiScreen& screen, void* user);
  static void onTab(const freeink::ui::ActionEvent& event, void* user);
  static void onTile(const freeink::ui::ActionEvent& event, void* user);
  void draw(UiScreen& screen);
  void drawTabs(UiScreen& screen);
  void drawTile(UiScreen& screen, freeink::ui::Rect cell, int place);
  // Built-in apps have the first tiles, then come the files.
  static bool isBuiltin(int index) { return index < static_cast<int>(builtinApps().size()); }
  static int fileIndex(int file) { return static_cast<int>(builtinApps().size()) + file; }
  const std::string& fileAt(int index) const { return files[index - builtinApps().size()]; }
  int firstGame() const { return fileIndex(static_cast<int>(appFiles)); }
  int tileCount() const { return fileIndex(0) + static_cast<int>(files.size()) + 1; }
  Layout layout() const;
  // Tiles have a place in the shown filter; an index names the same tile in every filter.
  int firstShown() const { return filter == Filter::Games ? firstGame() : 0; }
  int shownCount() const { return (filter == Filter::Apps ? firstGame() : tileCount() - 1) - firstShown() + 1; }
  int indexAt(int place) const { return place == shownCount() - 1 ? tileCount() - 1 : firstShown() + place; }
  int pageSize() const { return grid.columns * grid.rows; }
  int pageCount() const { return (shownCount() + pageSize() - 1) / pageSize(); }
  void setFilter(Filter next);
  bool isAddTile(int index) const { return index == tileCount() - 1; }
  std::string label(int index) const;
  void loadApps();
  // Selects a tile, reading the icons of its page when the page changes.
  void select(int place);
  void loadIcons();
  void open(int index, bool resume = false);
  void confirmDelete(int index);

  std::string openFile;
  std::vector<std::string> files;  // apps, then games
  size_t appFiles = 0;
  Layout grid;
  std::array<AppIcon, MAX_PAGE_TILES> icons;  // the icons on the shown page
  ButtonNavigator buttonNavigator;
  Filter filter = Filter::All;
  int tappedTab = -1;
  int selected = 0;  // a place, as is `tapped`
  int page = 0;
  bool showCursor = false;  // only after a button moved the selection
  int tapped = -1;
  bool tapHeld = false;
};
#endif
