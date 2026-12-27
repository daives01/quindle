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

// A paged grid of the built-in apps, then the Lua apps in /Apps. The last tile, "Add apps", opens file transfer.
// Holding a Lua app offers to delete it.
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
  static constexpr int COLUMNS = 3;
  static constexpr int ROWS = 4;
  static constexpr int PAGE = COLUMNS * ROWS;

  static void screenFn(UiScreen& screen, void* user);
  static void onTile(const freeink::ui::ActionEvent& event, void* user);
  void draw(UiScreen& screen);
  void drawTile(UiScreen& screen, freeink::ui::Rect cell, int index);
  // Built-in apps have the first tiles, then come the files.
  static bool isBuiltin(int index) { return index < static_cast<int>(builtinApps().size()); }
  static int fileIndex(int file) { return static_cast<int>(builtinApps().size()) + file; }
  const std::string& fileAt(int index) const { return files[index - builtinApps().size()]; }
  int tileCount() const { return fileIndex(0) + static_cast<int>(files.size()) + 1; }
  int pageCount() const { return (tileCount() + PAGE - 1) / PAGE; }
  bool isAddTile(int index) const { return index == tileCount() - 1; }
  std::string label(int index) const;
  void loadApps();
  // Selects a tile, reading the icons of its page when the page changes.
  void select(int index);
  void loadIcons();
  void open(int index, bool resume = false);
  void confirmDelete(int index);

  std::string openFile;
  std::vector<std::string> files;
  std::array<AppIcon, PAGE> icons;  // the icons on the shown page
  ButtonNavigator buttonNavigator;
  int selected = 0;
  int page = 0;
  bool showCursor = false;  // only after a button moved the selection
  int tapped = -1;
  bool tapHeld = false;
};
#endif
