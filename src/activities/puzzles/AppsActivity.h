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

// Paged rows of the built-in apps and the Lua files in /Apps marked as apps, then under "Games" the other Lua files.
// The last tile, "Add apps", opens file transfer. Holding a Lua app offers to delete it.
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

  // The rows of a page follow the screen. Games start on a row of their own, below a heading.
  struct Layout {
    freeink::ui::Rect body;
    int columns = 1;
    int rows = 1;
    int16_t rowHeight = 0;
    int16_t headingHeight = 0;
  };

  static void screenFn(UiScreen& screen, void* user);
  static void onTile(const freeink::ui::ActionEvent& event, void* user);
  void draw(UiScreen& screen);
  void drawTile(UiScreen& screen, freeink::ui::Rect cell, int index);
  // Built-in apps have the first tiles, then come the files.
  static bool isBuiltin(int index) { return index < static_cast<int>(builtinApps().size()); }
  static int fileIndex(int file) { return static_cast<int>(builtinApps().size()) + file; }
  const std::string& fileAt(int index) const { return files[index - builtinApps().size()]; }
  int firstGame() const { return fileIndex(static_cast<int>(appFiles)); }
  int tileCount() const { return fileIndex(0) + static_cast<int>(files.size()) + 1; }
  Layout layout() const;
  int rowOf(int index) const;
  int columnOf(int index) const;
  int pageOf(int index) const { return rowOf(index) / grid.rows; }
  int pageCount() const { return pageOf(tileCount() - 1) + 1; }
  int firstOnPage(int page) const;
  int slotOf(int index) const { return rowOf(index) % grid.rows * grid.columns + columnOf(index); }
  bool isAddTile(int index) const { return index == tileCount() - 1; }
  std::string label(int index) const;
  void loadApps();
  // Selects a tile, reading the icons of its page when the page changes.
  void select(int index);
  void loadIcons();
  void open(int index, bool resume = false);
  void confirmDelete(int index);

  std::string openFile;
  std::vector<std::string> files;  // apps, then games
  size_t appFiles = 0;
  Layout grid;
  std::array<AppIcon, MAX_PAGE_TILES> icons;  // the icons on the shown page
  ButtonNavigator buttonNavigator;
  int selected = 0;
  int page = 0;
  bool showCursor = false;  // only after a button moved the selection
  int tapped = -1;
  bool tapHeld = false;
};
#endif
