#include "AppsActivity.h"
#ifdef READER_PUZZLES
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>

#include "PuzzleActivity.h"
#include "StarterApps.generated.h"
#include "activities/ActivityManager.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId TILE = 1;
constexpr int16_t TILE_SIZE = 88;
constexpr int16_t NAME_GAP = 6;
constexpr int16_t HEADING_ABOVE = 20;
constexpr int16_t HEADING_BELOW = 14;

void installStarterApps() {
  if (!Storage.mkdir(AppsActivity::DIRECTORY)) {
    LOG_ERR("Apps", "Cannot create %s", AppsActivity::DIRECTORY);
    return;
  }
  for (const auto& app : STARTER_APPS) {
    char path[sizeof("/Apps/.lua") + PuzzleActivity::MAX_STEM];
    snprintf(path, sizeof(path), "%s/%s", AppsActivity::DIRECTORY, app.file);
    HalFile file;
    if (!Storage.openFileForWrite("Apps", path, file)) {
      LOG_ERR("Apps", "Cannot create %s", path);
      continue;
    }
    const bool written = file.write(app.source, app.size) == app.size;
    if (!file.close() || !written) {
      LOG_ERR("Apps", "Cannot write %s", path);
      Storage.remove(path);
    }
  }
}
}  // namespace

void AppsActivity::ensureFolder() {
  if (!Storage.exists(DIRECTORY)) installStarterApps();
}

bool AppsActivity::isAppFile(const std::string_view name) {
  constexpr std::string_view EXTENSION = ".lua";
  if (name.size() <= EXTENSION.size() || name.size() > PuzzleActivity::MAX_STEM + EXTENSION.size() ||
      name.substr(name.size() - EXTENSION.size()) != EXTENSION)
    return false;
  return name.substr(0, name.size() - EXTENSION.size())
             .find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
         std::string_view::npos;
}

void AppsActivity::onEnter() {
  Activity::onEnter();
  ensureFolder();
  resetUi();
  grid = layout();
  loadApps();
  loadIcons();
  app.on(TILE, &AppsActivity::onTile, this);
  app.setScreen(&AppsActivity::screenFn, this);
  // Without this first draw the app replaces the sleep screen directly.
  if (std::find(files.begin(), files.end(), openFile) == files.end()) openFile.clear();
  if (openFile.empty()) requestUpdate();
}

void AppsActivity::loadApps() {
  files.clear();
  auto root = Storage.open(DIRECTORY);
  if (root && root.isDirectory()) {
    root.rewindDirectory();
    size_t entryCount = 0;
    for (auto file = root.openNextFile(); file; file = root.openNextFile()) ++entryCount;
    root.rewindDirectory();
    files.reserve(std::min(entryCount, MAX_APPS));
    // Longer names are cut here and then fail isAppFile().
    char name[PuzzleActivity::MAX_STEM + 16];
    for (auto file = root.openNextFile(); file && files.size() < MAX_APPS; file = root.openNextFile()) {
      file.getName(name, sizeof(name));
      if (!file.isDirectory() && isAppFile(name)) files.emplace_back(name);
    }
    root.close();
  }
  std::sort(files.begin(), files.end(),
            [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
  appFiles = 0;
  auto source = makeUniqueNoThrow<char[]>(AppIcon::MAX_SOURCE);
  if (!source) {
    LOG_ERR("Apps", "OOM: app buffer (%u bytes)", static_cast<unsigned>(AppIcon::MAX_SOURCE));
    return;
  }
  const auto games = std::stable_partition(files.begin(), files.end(), [&source](const std::string& name) {
    const std::string path = std::string(DIRECTORY) + "/" + name;
    HalFile file;
    if (!Storage.openFileForRead("Apps", path, file)) return false;
    const int read = file.read(source.get(), AppIcon::MAX_SOURCE);
    return read > 0 && isMarkedAsApp({source.get(), static_cast<size_t>(read)});
  });
  appFiles = static_cast<size_t>(games - files.begin());
}

AppsActivity::Layout AppsActivity::layout() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect area = UITheme::getContentArea(renderer);
  const int nameHeight = renderer.getLineHeight(SMALL_FONT_ID);
  const int side = std::max(metrics.headerSidePadding, area.x);
  const int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  // The page number has a line of its own.
  const int bottom =
      renderer.getScreenHeight() - metrics.buttonHintsHeight - navbar::height() - nameHeight - 2 * NAME_GAP;
  Layout result;
  result.body =
      fui::Rect{static_cast<int16_t>(side), static_cast<int16_t>(top),
                static_cast<int16_t>(renderer.getScreenWidth() - 2 * side), static_cast<int16_t>(bottom - top)};
  result.headingHeight = static_cast<int16_t>(HEADING_ABOVE + renderer.getLineHeight(UI_12_FONT_ID) + HEADING_BELOW);
  const int height = result.body.height - result.headingHeight;
  result.columns = result.body.width / (TILE_SIZE + 48);
  result.rows = std::clamp(height / (TILE_SIZE + NAME_GAP + nameHeight + 4), 1, MAX_PAGE_TILES / result.columns);
  result.rowHeight = static_cast<int16_t>(height / result.rows);
  return result;
}

int AppsActivity::rowOf(const int index) const {
  if (index < firstGame()) return index / grid.columns;
  return (firstGame() + grid.columns - 1) / grid.columns + (index - firstGame()) / grid.columns;
}

int AppsActivity::columnOf(const int index) const {
  return (index < firstGame() ? index : index - firstGame()) % grid.columns;
}

int AppsActivity::firstOnPage(const int page) const {
  int index = 0;
  while (index < tileCount() - 1 && pageOf(index) < page) ++index;
  return index;
}

void AppsActivity::loadIcons() {
  icons.fill(AppIcon{});
  const int first = firstOnPage(page);
  int end = first;
  while (end < tileCount() - 1 && pageOf(end) == page) ++end;
  for (int i = first; i < end && isBuiltin(i); ++i) icons[slotOf(i)].fromBitmap(builtinApps()[i].icon);
  // One buffer for the page; too large for the task stack.
  auto source = makeUniqueNoThrow<char[]>(AppIcon::MAX_SOURCE);
  if (!source) {
    LOG_ERR("Apps", "OOM: icon buffer (%u bytes)", static_cast<unsigned>(AppIcon::MAX_SOURCE));
    return;
  }
  for (int i = std::max(first, fileIndex(0)); i < end; ++i) {
    char path[sizeof("/Apps/.lua") + PuzzleActivity::MAX_STEM];
    snprintf(path, sizeof(path), "%s/%s", DIRECTORY, fileAt(i).c_str());
    HalFile file;
    if (!Storage.openFileForRead("Apps", path, file)) continue;
    const int read = file.read(source.get(), AppIcon::MAX_SOURCE);
    if (read > 0) icons[slotOf(i)].parse(source.get(), static_cast<size_t>(read));
  }
}

std::string AppsActivity::label(const int index) const {
  if (isAddTile(index)) return tr(STR_ADD_APPS);
  if (isBuiltin(index)) return I18N.get(builtinApps()[index].name);
  std::string text = fileAt(index);
  text.resize(text.size() - 4);
  std::replace(text.begin(), text.end(), '_', ' ');
  return text;
}

void AppsActivity::select(const int index) {
  {
    RenderLock lock(*this);
    selected = std::clamp(index, 0, tileCount() - 1);
    if (pageOf(selected) != page) {
      page = pageOf(selected);
      loadIcons();
    }
  }
  requestUpdate();
}

void AppsActivity::onTile(const fui::ActionEvent& event, void* user) {
  auto& self = *static_cast<AppsActivity*>(user);
  self.tapped = event.value;
  self.tapHeld = event.longPress;
  self.app.clearTapFlash();
}

void AppsActivity::loop() {
  if (!openFile.empty()) {
    const auto file = std::find(files.begin(), files.end(), openFile);
    openFile.clear();
    if (file != files.end()) open(fileIndex(static_cast<int>(file - files.begin())), /*resume=*/true);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onGoHome(HomeMenuItem::APPS);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    open(selected);
    return;
  }
  tapped = -1;
  routeTouch(mappedInput, /*withLongPress=*/true);
  if (tapped >= 0 && tapped < tileCount()) {
    if (!tapHeld) {
      open(tapped);
    } else if (!isAddTile(tapped) && !isBuiltin(tapped)) {
      confirmDelete(tapped);
    }
    return;
  }
  const auto swipe = mappedInput.wasSwipe();
  if (swipe != MappedInputManager::SwipeDir::None) {
    const bool forward = swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Left;
    const int target = page + (forward ? 1 : -1);
    if (target >= 0 && target < pageCount()) {
      showCursor = false;
      select(firstOnPage(target));
    }
    return;
  }
  // The first press only shows where the selection is.
  const auto step = [this](const int index) {
    const bool visible = showCursor;
    showCursor = true;
    select(visible ? index : selected);
  };
  buttonNavigator.onNext([&] { step(ButtonNavigator::nextIndex(selected, tileCount())); });
  buttonNavigator.onPrevious([&] { step(ButtonNavigator::previousIndex(selected, tileCount())); });
}

void AppsActivity::open(const int index, const bool resume) {
  if (isAddTile(index)) {
    activityManager.goToFileTransfer(/*addingApps=*/true);
    return;
  }
  std::unique_ptr<Activity> opened;
  if (isBuiltin(index)) {
    opened = builtinApps()[index].create(renderer, mappedInput);
  } else {
    opened = makeUniqueNoThrow<PuzzleActivity>(renderer, mappedInput, fileAt(index).c_str(), resume);
  }
  if (!opened) {
    LOG_ERR("Apps", "OOM: %s", label(index).c_str());
    return;
  }
  selected = index;
  startActivityForResult(std::move(opened), [](const ActivityResult&) {});
}

void AppsActivity::confirmDelete(const int index) {
  auto dialog = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_DELETE_ITEM_CONFIRM),
                                                        label(index), std::string{}, tr(STR_DELETE));
  if (!dialog) {
    LOG_ERR("Apps", "OOM: delete dialog");
    return;
  }
  startActivityForResult(std::move(dialog), [this, file = fileAt(index)](const ActivityResult& result) {
    if (result.isCancelled) return;
    // The app's save stays, so adding the app again continues the game.
    const std::string path = std::string(DIRECTORY) + "/" + file;
    if (!Storage.remove(path.c_str())) LOG_ERR("Apps", "Cannot delete %s", path.c_str());
    RenderLock lock(*this);
    loadApps();
    selected = std::min(selected, tileCount() - 1);
    page = std::min(page, pageCount() - 1);
    loadIcons();
  });
}

void AppsActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight}, tr(STR_APPS));
  renderUi();
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  if (navbar::height() > 0) navbar::draw(renderer, navbar::top(renderer), navTab());
  renderer.displayBuffer();
}

void AppsActivity::screenFn(UiScreen& screen, void* user) { static_cast<AppsActivity*>(user)->draw(screen); }

void AppsActivity::draw(UiScreen& screen) {
  auto small = screen.theme().smallText;
  small.align = fui::TextAlign::Center;
  if (pageCount() > 1) {
    char text[12];
    snprintf(text, sizeof(text), "%d / %d", page + 1, pageCount());
    const int16_t height = screen.target().lineHeight(small.font);
    screen.target().text(fui::Rect{grid.body.x, grid.body.bottom(), grid.body.width, height}, text, small);
  }
  const int width = grid.body.width / grid.columns;
  int16_t top = grid.body.y;
  for (int i = firstOnPage(page); i < tileCount() && pageOf(i) == page; ++i) {
    if (i == firstGame()) {
      auto heading = screen.theme().bodyText;
      heading.bold = true;
      const int16_t y = top + rowOf(i) % grid.rows * grid.rowHeight + HEADING_ABOVE;
      screen.target().text(fui::Rect{grid.body.x, y, grid.body.width, screen.target().lineHeight(heading.font)},
                           tr(STR_GAMES), heading);
      top += grid.headingHeight;
    }
    drawTile(screen,
             fui::Rect{static_cast<int16_t>(grid.body.x + columnOf(i) * width),
                       static_cast<int16_t>(top + rowOf(i) % grid.rows * grid.rowHeight), static_cast<int16_t>(width),
                       grid.rowHeight},
             i);
  }
}

void AppsActivity::drawTile(UiScreen& screen, const fui::Rect cell, const int index) {
  constexpr int ICON_SIZE = 72;
  constexpr uint8_t RADIUS = 18;
  auto& target = screen.target();
  const auto ink = fui::Paint::solid(fui::Color::Black);
  auto name = screen.theme().smallText;
  name.align = fui::TextAlign::Center;
  name.maxLines = 1;
  const int16_t nameHeight = target.lineHeight(name.font);
  const int16_t gap = NAME_GAP;
  const fui::Rect tile{static_cast<int16_t>(cell.x + (cell.width - TILE_SIZE) / 2),
                       static_cast<int16_t>(cell.y + std::max(0, (cell.height - TILE_SIZE - gap - nameHeight) / 2)),
                       TILE_SIZE, TILE_SIZE};
  if (showCursor && index == selected) {
    target.fill(tile.inset(fui::Insets{-8, -8, -8, -8}), fui::Paint::dither(fui::Color::LightGray), RADIUS + 8);
    target.fill(tile, fui::Paint::solid(fui::Color::White), RADIUS);
  }
  target.stroke(tile, ink, 2, RADIUS);

  const std::string text = label(index);
  const int centerX = tile.x + TILE_SIZE / 2;
  const int centerY = tile.y + TILE_SIZE / 2;
  if (isAddTile(index)) {
    constexpr int ARM = 18;
    renderer.fillRect(centerX - ARM, centerY - 2, 2 * ARM, 4);
    renderer.fillRect(centerX - 2, centerY - ARM, 4, 2 * ARM);
  } else if (const AppIcon& icon = icons[slotOf(index)]; icon.size > 0) {
    const int scale = ICON_SIZE / icon.size;
    const int left = centerX - icon.size * scale / 2;
    const int top = centerY - icon.size * scale / 2;
    for (int y = 0; y < icon.size; ++y) {
      for (int x = 0; x < icon.size; ++x) {
        const int start = x;
        while (x < icon.size && (icon.rows[y] >> x & 1)) ++x;
        if (x > start) renderer.fillRect(left + start * scale, top + y * scale, (x - start) * scale, scale);
      }
    }
  } else {
    // An app without an icon shows its first letter.
    auto letter = screen.theme().titleText;
    letter.align = fui::TextAlign::Center;
    letter.bold = true;
    const char initial[] = {text[0], 0};
    const int16_t letterHeight = target.lineHeight(letter.font);
    target.text(fui::Rect{tile.x, static_cast<int16_t>(centerY - letterHeight / 2), TILE_SIZE, letterHeight}, initial,
                letter);
  }
  target.text(fui::Rect{static_cast<int16_t>(cell.x + 4), static_cast<int16_t>(tile.bottom() + gap),
                        static_cast<int16_t>(cell.width - 8), nameHeight},
              text.c_str(), name);
  screen.frame().hit(cell, TILE, static_cast<int16_t>(index), fui::InputTouch | fui::InputLongPress);
}
#endif
