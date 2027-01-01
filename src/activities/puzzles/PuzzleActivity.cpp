#include "PuzzleActivity.h"
#ifdef READER_PUZZLES
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>

#include <algorithm>
#include <string_view>

#include "ChessPieces.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr int SIDE = 15;
constexpr int GAP = 12;
constexpr int LEVEL_HEIGHT = 60;
}  // namespace

PuzzleActivity::PuzzleActivity(GfxRenderer& r, MappedInputManager& m, const char* file, const bool resume)
    : Activity("Puzzle", r, m), resume(resume) {
  snprintf(save, sizeof(save), "/Apps/.%s.save", file);
  snprintf(title, sizeof(title), "%.*s", static_cast<int>(strlen(file)) - 4, file);
}

void PuzzleActivity::onEnter() {
  Activity::onEnter();
  HalFile f;
  // The SDK may leave only the backup between the two renames in replaceFile().
  char backup[sizeof(save) + 4];
  snprintf(backup, sizeof(backup), "%s.bak", save);
  if (Storage.exists(save)) {
    // With both, power went after the new save was in place and before the old one was deleted. The
    // SDK would go back to the old one at the next write, so delete it, if the new one is whole.
    if (Storage.exists(backup)) {
      const bool whole = Storage.openFileForRead("Puzzle", save, f) && f.size() == PuzzleVM::saveSize;
      f.close();
      if (!whole || !Storage.remove(backup)) {
        requestUpdate();
        return;
      }
    }
    source = SaveSource::Primary;
  } else if (Storage.exists(backup)) {
    source = SaveSource::Backup;
  }
  if (source != SaveSource::New) {
    const char* existing = source == SaveSource::Primary ? save : backup;
    if (!Storage.openFileForRead("Puzzle", existing, f) || f.size() != PuzzleVM::saveSize ||
        f.read(game.frame.save, PuzzleVM::saveSize) != PuzzleVM::saveSize || !f.close()) {
      requestUpdate();
      return;
    }
  }
  const bool loaded = loadApp();
  {
    RenderLock lock(*this);
    ready = loaded;
    menu = loaded && game.frame.levels[0] && !resume;
    lastStep = millis();
  }
  LOG_INF("Puzzle", "started=%d peak=%u", ready, static_cast<unsigned>(game.peak()));
  requestUpdate();
}

bool PuzzleActivity::loadApp() {
  HalFile f;
  char path[sizeof("/Apps/.lua") + MAX_STEM];
  snprintf(path, sizeof(path), "/Apps/%s.lua", title);
  if (!Storage.openFileForRead("Puzzle", path, f)) return false;
  const size_t size = f.size();
  const size_t n = std::min(size, PuzzleSource::prefix);
  // A bounded, fallible source buffer keeps the chunk off the loop stack.
  auto src = makeUniqueNoThrow<char[]>(n);
  if (!src || !n || f.read(src.get(), n) != static_cast<int>(n)) return false;
  if (!app.parse({src.get(), n}, size)) return false;
  if (app.data) {
    char line[PuzzleVM::maxRecord + 2];
    if (!f.seek(app.data)) return false;
    const int got = f.read(line, sizeof(line));
    if (got <= 0 || !app.records({line, static_cast<size_t>(got)}, size)) return false;
  }
  if (!f.close()) return false;
  game.readRecord = &PuzzleActivity::readRecord;
  game.recordContext = this;
  return game.start(src.get(), app.code);
}

size_t PuzzleActivity::readRecord(void* context, const int n, char* dst, const size_t capacity) {
  const auto& self = *static_cast<PuzzleActivity*>(context);
  if (n < 1 || static_cast<size_t>(n) > self.app.count || self.app.length > capacity) return 0;
  char path[sizeof("/Apps/.lua") + MAX_STEM];
  snprintf(path, sizeof(path), "/Apps/%s.lua", self.title);
  HalFile f;
  if (!Storage.openFileForRead("Puzzle", path, f)) return 0;
  const size_t start = self.app.data + (n - 1) * self.app.stride;
  const size_t length = self.app.length;
  if (!f.seek(start) || f.read(dst, length) != static_cast<int>(length)) return 0;
  return length;
}

bool PuzzleActivity::persist() {
  if (!dirty) return true;
  char backup[sizeof(save) + 4];
  snprintf(backup, sizeof(backup), "%s.bak", save);
  if (source == SaveSource::ReplaceFailed) {
    // The SDK may have failed both publication and rollback. Retry only with one known copy.
    const bool primary = Storage.exists(save);
    const bool previous = Storage.exists(backup);
    if (primary == previous) return false;
    source = primary ? SaveSource::Primary : SaveSource::Backup;
  }
  if (source == SaveSource::Backup) {
    // Track recovery before a later write can fail so Back can retry.
    if (Storage.exists(save) || !Storage.rename(backup, save)) return false;
    source = SaveSource::Primary;
  }
  char tmp[sizeof(save) + 4];
  snprintf(tmp, sizeof(tmp), "%s.tmp", save);
  HalFile f;
  if (!Storage.openFileForWrite("Puzzle", tmp, f)) return false;
  ScopedCleanup cleanup{[&] {
    if (dirty) Storage.remove(tmp);
  }};
  const bool written = f.write(game.frame.save, PuzzleVM::saveSize) == PuzzleVM::saveSize;
  if (!f.close() || !written) return false;
  // A failed initial lookup can look like a missing save. Never replace one we did not load.
  if (Storage.exists(backup)) return false;
  if (source == SaveSource::New) {
    if (Storage.exists(save) || !Storage.rename(tmp, save)) return false;
  } else if (!Storage.replaceFile(tmp, save)) {
    source = SaveSource::ReplaceFailed;
    return false;
  }
  source = SaveSource::Primary;
  dirty = false;
  return true;
}
std::string PuzzleActivity::openApp() const { return ready && !menu ? std::string(title) + ".lua" : std::string(); }

int PuzzleActivity::takeSeconds() {
  const unsigned long now = millis();
  const unsigned long seconds = (now - lastStep) / 1000;
  // Keep the part of a second for the next call.
  lastStep = seconds > MAX_PAUSE ? now : lastStep + seconds * 1000;
  return static_cast<int>(std::min(seconds, MAX_PAUSE));
}

// Plays the waiting taps and counts the time since the last one before the board is left. Needs the render lock.
void PuzzleActivity::passTime() {
  applyTaps();
  if (!ready || menu) return;
  ready = game.step(PuzzleVM::leaving, takeSeconds());
  dirty |= game.saveChanged;
}

void PuzzleActivity::prepareForSleep() {
  if (!leaving && !saveFailed) passTime();
  leaving = true;
  if (!persist()) LOG_ERR("Puzzle", "save failed");
}
void PuzzleActivity::onExit() {
  prepareForSleep();
  game.stop();
  Activity::onExit();
}
PuzzleActivity::Board PuzzleActivity::board() const {
  int t, r, b, l;
  renderer.getOrientedViewableTRBL(&t, &r, &b, &l);
  const auto& layout = game.layout;
  const int w = renderer.getScreenWidth() - l - r - 2 * SIDE;
  // Four numbers fit beside a row or above a column.
  const int left = layout.clues ? renderer.getTextWidth(SMALL_FONT_ID, "0 0 0 0") + 8 : 0;
  const int top = layout.clues ? 4 * renderer.getLineHeight(SMALL_FONT_ID) + 4 : 0;
  Board g{};
  g.wordHeight = renderer.getLineHeight(UI_12_FONT_ID) + 20;
  const auto& metrics = UITheme::getInstance().getMetrics();
  g.messageY = std::max(t, metrics.topPadding) + metrics.headerHeight + GAP;
  g.y = g.messageY + renderer.getLineHeight(UI_10_FONT_ID) + GAP + top;
  // Room below the board for a row of characters, as large as the squares, and a row of words.
  const int h = renderer.getScreenHeight() - b - g.y - g.wordHeight - 3 * GAP;
  g.pitch =
      std::max(1, std::min((w - left) / layout.columns, h / (layout.rows + (layout.clues || layout.chess ? 0 : 1))));
  g.x = l + SIDE + left + (w - left - layout.columns * g.pitch) / 2;
  g.toolsY = g.y + layout.rows * g.pitch + GAP;
  return g;
}

PuzzleActivity::Level PuzzleActivity::nextLevel(std::string_view& rest) {
  auto item = rest.substr(0, rest.find('|'));
  rest.remove_prefix(std::min(item.size() + 1, rest.size()));
  Level level{};
  level.current = !item.empty() && item[0] == '*';
  item.remove_prefix(level.current);
  level.name = item.substr(0, item.find(':'));
  item.remove_prefix(std::min(level.name.size() + 1, item.size()));
  level.progress = item;
  return level;
}

Rect PuzzleActivity::levelRow(const int index) const {
  int t, r, b, l;
  renderer.getOrientedViewableTRBL(&t, &r, &b, &l);
  const auto& metrics = UITheme::getInstance().getMetrics();
  const std::string_view levels = game.frame.levels;
  const int count = 1 + static_cast<int>(std::count(levels.begin(), levels.end(), '|'));
  const int top = std::max(t, metrics.topPadding) + metrics.headerHeight + 2 * GAP;
  const int pitch = std::min(LEVEL_HEIGHT + GAP, (renderer.getScreenHeight() - b - top) / count);
  return Rect{l + SIDE, top + index * pitch, renderer.getScreenWidth() - l - r - 2 * SIDE, pitch - GAP};
}

bool PuzzleActivity::isWords(const std::string_view row) {
  return row.find('|') != std::string_view::npos || (!row.empty() && row[0] == '*');
}

std::string_view PuzzleActivity::nextCharacter(std::string_view& row, bool& gray) {
  gray = row.size() > 1 && row[0] == '~';
  row.remove_prefix(gray);
  const auto character = row.substr(0, 1);
  row.remove_prefix(character.size());
  return character;
}

int PuzzleActivity::buttonCount(std::string_view row) {
  if (isWords(row)) return 1 + static_cast<int>(std::count(row.begin(), row.end(), '|'));
  int count = 0;
  for (bool gray; !row.empty(); count++) nextCharacter(row, gray);
  return count;
}

int PuzzleActivity::buttonAt(const std::string_view row, const int x, const int width) {
  if (x < 0 || x >= width || row.empty()) return -1;
  const int count = buttonCount(row);
  // Characters share the row with room for nine, so fewer stay square.
  const int button = x * (isWords(row) ? count : std::max(count, 9)) / width;
  return button < count ? button : -1;
}

int PuzzleActivity::toolAt(std::string_view tools, const Board& g, const int x, const int y,
                           std::string_view& label) const {
  const int width = game.layout.columns * g.pitch;
  int first = PuzzleVM::firstTool, top = g.toolsY;
  while (!tools.empty()) {
    auto row = tools.substr(0, tools.find('/'));
    const int height = isWords(row) ? g.wordHeight : g.pitch;
    if (y >= top && y < top + height) {
      const int button = buttonAt(row, x - g.x, width);
      if (button < 0) return 0;
      if (isWords(row)) {
        for (int i = 0; i < button; i++) row.remove_prefix(row.find('|') + 1);
        label = row.substr(0, row.find('|'));
      } else {
        bool gray;
        for (int i = 0; i <= button; i++) label = nextCharacter(row, gray);
      }
      return first + button;
    }
    top += height + GAP;
    first += buttonCount(row);
    tools.remove_prefix(std::min(row.size() + 1, tools.size()));
  }
  return 0;
}

int PuzzleActivity::keyAt(const Board& g, const Tap& tap) const {
  const auto& layout = game.layout;
  const int x = tap.x, y = tap.y;
  if (menu) {
    int key = PuzzleVM::firstLevel;
    for (std::string_view rest = game.frame.levels; !rest.empty() && key < PuzzleVM::firstLevel + PuzzleVM::maxLevels;
         key++) {
      nextLevel(rest);
      const auto row = levelRow(key - PuzzleVM::firstLevel);
      if (x >= row.x && x < row.x + row.width && y >= row.y && y < row.y + row.height) return key;
    }
    return 0;
  }
  if (x >= g.x && x < g.x + layout.columns * g.pitch && y >= g.y && y < g.y + layout.rows * g.pitch) {
    return PuzzleVM::squareKey(1 + (y - g.y) / g.pitch * layout.columns + (x - g.x) / g.pitch);
  }
  // A button that changed since the tap, such as one now asking to confirm, was not what the finger aimed at.
  std::string_view seen, current;
  const int key = toolAt(game.frame.tools, g, x, y, current);
  return key && toolAt(tap.tools, g, x, y, seen) == key && seen == current ? key : 0;
}

void PuzzleActivity::syncShown() {
  if (!painted || display.passesPending()) return;
  memcpy(shownTools, game.frame.tools, sizeof(shownTools));
  newScreen = false;
}

void PuzzleActivity::addTap(const int x, const int y) {
  syncShown();
  if (newScreen || tapCount == MAX_TAPS || !activityManager.isForegroundPainted()) return;
  Tap& tap = taps[tapCount++];
  tap.x = x;
  tap.y = y;
  memcpy(tap.tools, shownTools, sizeof(tap.tools));
}

// Plays the waiting taps and returns whether to redraw. Needs the render lock.
bool PuzzleActivity::applyTaps() {
  syncShown();
  bool redraw = false;
  for (int i = 0; i < tapCount && ready && !newScreen; i++) {
    const int key = keyAt(board(), taps[i]);
    if (!key) continue;
    const int seconds = takeSeconds();
    ready = game.step(key, menu ? 0 : seconds);
    dirty |= game.saveChanged;
    LOG_DBG("Puzzle", "tap=%d ready=%d", key, ready);
    if (ready && !game.displayChanged && !game.boardChanged && !menu) continue;
    newScreen = menu || game.boardChanged;
    menu = false;
    painted = false;
    redraw = true;
  }
  tapCount = 0;
  return redraw;
}

bool PuzzleActivity::saveBeforeLeaving() {
  if (!saveFailed) {
    RenderLock lock(*this);
    passTime();
  }
  if (!persist()) {
    {
      RenderLock lock(*this);
      painted = false;
      saveFailed = true;
    }
    requestUpdate();
    return false;
  }
  return true;
}

bool PuzzleActivity::handleHomeGesture() {
  if (!saveBeforeLeaving()) return true;
  leaving = true;
  return false;
}

void PuzzleActivity::loop() {
  bool back = mappedInput.wasReleased(MappedInputManager::Button::Back);
  if (saveFailed) {
    int x, y;
    const int top = renderer.getScreenHeight() / 2;
    if (painted && mappedInput.wasScreenTapped(x, y) && y >= top && y < top + LEVEL_HEIGHT && x >= SIDE &&
        x < renderer.getScreenWidth() - SIDE) {
      if (x >= renderer.getScreenWidth() / 2) {
        dirty = false;
        leaving = true;
        finish();
        return;
      }
      back = true;
    }
    if (!back) return;
  }
  if (back) {
    if (!saveBeforeLeaving()) return;
    if (ready && !menu && game.frame.levels[0]) {
      {
        RenderLock lock(*this);
        menu = true;
        saveFailed = false;
        painted = false;
        newScreen = true;
        tapCount = 0;
      }
      requestUpdate();
      return;
    }
    leaving = true;
    finish();
    return;
  }
  int x, y;
  if (ready && mappedInput.wasScreenTapped(x, y)) addTap(x, y);
  if (!tapCount) return;
  bool redraw;
  {
    // Waiting for the lock would stop touch input until the refresh ends.
    RenderLock lock(RenderLock::Mode::Try);
    if (!lock.ownsLock()) return;
    redraw = applyTaps();
  }
  if (redraw) requestUpdate();
}
void PuzzleActivity::drawCells(const Board& g) {
  const auto& layout = game.layout;
  const int p = g.pitch;
  const int font = p >= 41 ? UI_12_FONT_ID : UI_10_FONT_ID;
  const int textOffset = (p - renderer.getLineHeight(font)) / 2;
  for (int i = 0; i < layout.columns * layout.rows; i++) {
    const int column = i % layout.columns, row = i / layout.columns;
    const int x = g.x + column * p, y = g.y + row * p;
    const int v = game.frame.cells[i];
    const int code = v < 0 ? -v : v;
    // Codes 1 to 9 are printed digits: bold on a dotted square.
    const char glyph[] = {static_cast<char>(code < 10 ? '0' + code : code), 0};
    const auto style = code < 10 ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    if (layout.chess) {
      // Night mode swaps black and white, so swap the squares and pieces to keep their colors.
      const bool night = display.isInverted();
      if (((column + row) % 2 != 0) != night) renderer.fillRectDither(x, y, p, p, Color::LightGray);
      drawPiece(x, y, p, night && glyph[0] >= 'A' ? static_cast<char>(glyph[0] ^ 0x20) : glyph[0]);
      if (v < 0) renderer.drawRect(x + 1, y + 1, p - 1, p - 1, 4, true);
      continue;
    }
    if (v < 0) {
      renderer.fillRect(x + 2, y + 2, p - 3, p - 3);
    } else if (code < 10) {
      for (int dy = 4; dy < p - 1; dy += 2) {
        for (int dx = 4 + dy % 4; dx < p - 1; dx += 4) {
          // Keep the digit itself clear.
          const bool clear = abs(dx - p / 2) < p / 5 && abs(dy - p / 2) < p / 4;
          if (!clear) renderer.drawPixel(x + dx, y + dy);
        }
      }
    }
    if (glyph[0] != ' ')
      renderer.drawText(font, x + (p - renderer.getTextWidth(font, glyph, style)) / 2, y + textOffset, glyph, v >= 0,
                        style);
    if (layout.notes && game.frame.notes[i]) drawNotes(x, y, p, game.frame.notes[i], v >= 0);
  }
  const int width = layout.columns * p, height = layout.rows * p;
  // Lines around a box are heavy and centered on the grid line.
  const auto heavy = [&](const int i) { return layout.box > 0 && i % layout.box == 0; };
  const auto weight = [&](const int i, const int last) { return heavy(i) ? 4 : i == 0 || i == last ? 2 : 1; };
  const auto offset = [&](const int i) { return heavy(i) ? -1 : 0; };
  for (int i = 0; i <= layout.columns; i++) {
    if (layout.chess && i % layout.columns) continue;
    renderer.fillRect(g.x + i * p + offset(i), g.y, weight(i, layout.columns), height + 1);
  }
  for (int i = 0; i <= layout.rows; i++) {
    if (layout.chess && i % layout.rows) continue;
    renderer.fillRect(g.x + offset(0), g.y + i * p + offset(i), width + weight(0, layout.columns),
                      weight(i, layout.rows));
  }
}

void PuzzleActivity::drawPiece(const int x, const int y, const int size, const char piece) {
  constexpr std::string_view ORDER = "KQRBNPkqrbnp";
  const size_t index = ORDER.find(piece);
  if (index == std::string_view::npos) return;
  const int side = std::min(size, CHESS_PIECE_SIZE);
  const int left = x + (size - side) / 2, top = y + (size - side) / 2;
  for (int j = 0; j < side; j++) {
    for (int i = 0; i < side; i++) {
      const int sx = i * CHESS_PIECE_SIZE / side, sy = j * CHESS_PIECE_SIZE / side;
      const int byte = sy * (CHESS_PIECE_SIZE / 8) + sx / 8, bit = 0x80 >> (sx % 8);
      if (CHESS_PIECES[index][0][byte] & bit) {
        renderer.drawPixel(left + i, top + j, (CHESS_PIECES[index][1][byte] & bit) != 0);
      }
    }
  }
}

void PuzzleActivity::drawClues(const Board& g) {
  const auto& layout = game.layout;
  const int line = renderer.getLineHeight(SMALL_FONT_ID);
  for (int i = 0; i < layout.columns; i++) {
    // The last number sits just above the board.
    std::string_view rest = game.frame.clues[i];
    for (int y = g.y - line - 2; !rest.empty(); y -= line) {
      const size_t space = rest.rfind(' ');
      const size_t start = space == std::string_view::npos ? 0 : space + 1;
      char number[4]{};
      rest.copy(number, sizeof(number) - 1, start);
      renderer.drawText(SMALL_FONT_ID, g.x + i * g.pitch + (g.pitch - renderer.getTextWidth(SMALL_FONT_ID, number)) / 2,
                        y, number);
      rest = rest.substr(0, start ? start - 1 : 0);
    }
  }
  for (int i = 0; i < layout.rows; i++) {
    const char* text = game.frame.clues[layout.columns + i];
    renderer.drawText(SMALL_FONT_ID, g.x - renderer.getTextWidth(SMALL_FONT_ID, text) - 6,
                      g.y + i * g.pitch + (g.pitch - line) / 2, text);
  }
}

void PuzzleActivity::drawNotes(const int x, const int y, const int size, const uint16_t notes, const bool black) {
  // 3x5 digits, one octal digit per row with the left pixel highest.
  static constexpr uint16_t DIGITS[] = {026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717};
  const int cell = size / 3;
  const int scale = std::max(1, cell / 7);
  for (int digit = 0; digit < 9; digit++) {
    if (!(notes >> digit & 1)) continue;
    const int left = x + digit % 3 * cell + (cell - 3 * scale) / 2 + 1;
    const int top = y + digit / 3 * cell + (cell - 5 * scale) / 2 + 1;
    for (int pixel = 0; pixel < 15; pixel++) {
      if (DIGITS[digit] >> (14 - pixel) & 1) {
        renderer.fillRect(left + pixel % 3 * scale, top + pixel / 3 * scale, scale, scale, black);
      }
    }
  }
}

void PuzzleActivity::drawButtons(std::string_view row, const int x, const int y, const int width, const int height,
                                 const int font) {
  const bool words = isWords(row);
  const int count = buttonCount(row);
  const int slots = words ? count : std::max(count, 9);
  const int gap = words ? 5 : 1;
  for (int i = 0; i < count; i++) {
    bool gray = false;
    const auto label = words ? row.substr(0, row.find('|')) : nextCharacter(row, gray);
    const bool selected = words && !label.empty() && label[0] == '*';
    char text[sizeof(game.frame.tools)]{};
    label.substr(selected).copy(text, sizeof(text) - 1);
    const int left = x + i * width / slots + (i ? gap : 0);
    const int w = x + (i + 1) * width / slots - (i + 1 < slots ? gap : 0) - left;
    if (selected) {
      renderer.fillRoundedRect(left, y, w, height, 5, Color::Black);
    } else {
      renderer.drawRoundedRect(left, y, w, height, 1, 5, true);
    }
    renderer.drawText(font, left + (w - renderer.getTextWidth(font, text)) / 2,
                      y + (height - renderer.getLineHeight(font)) / 2, text, !selected);
    if (gray) {
      for (int dy = 0; dy < height; dy++) {
        for (int dx = dy % 2; dx < w; dx += 2) renderer.drawPixel(left + dx, y + dy, false);
      }
    }
    if (words) row.remove_prefix(std::min(label.size() + 1, row.size()));
  }
}

void PuzzleActivity::drawMenu() {
  int index = 0;
  for (std::string_view rest = game.frame.levels; !rest.empty() && index < PuzzleVM::maxLevels; index++) {
    const auto level = nextLevel(rest);
    const auto row = levelRow(index);
    char name[32], progress[16];
    snprintf(name, sizeof(name), "%.*s", static_cast<int>(level.name.size()), level.name.data());
    snprintf(progress, sizeof(progress), "%.*s", static_cast<int>(level.progress.size()), level.progress.data());
    // The level played last is filled.
    if (level.current) {
      renderer.fillRoundedRect(row.x, row.y, row.width, row.height, 5, Color::Black);
    } else {
      renderer.drawRoundedRect(row.x, row.y, row.width, row.height, 1, 5, true);
    }
    renderer.drawText(UI_12_FONT_ID, row.x + 24, row.y + (row.height - renderer.getLineHeight(UI_12_FONT_ID)) / 2, name,
                      !level.current);
    renderer.drawText(UI_10_FONT_ID, row.x + row.width - 24 - renderer.getTextWidth(UI_10_FONT_ID, progress),
                      row.y + (row.height - renderer.getLineHeight(UI_10_FONT_ID)) / 2, progress, !level.current);
  }
}

void PuzzleActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  // The name of the app, and in a game also its level: "Sudoku: Easy".
  char heading[MAX_STEM + 32];
  snprintf(heading, sizeof(heading), "%s", title);
  if (ready && !menu) {
    for (std::string_view rest = game.frame.levels; !rest.empty();) {
      const auto level = nextLevel(rest);
      if (level.current) {
        snprintf(heading, sizeof(heading), "%s: %.*s", title, static_cast<int>(level.name.size()), level.name.data());
      }
    }
  }
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight}, heading);
  if (saveFailed) {
    const int top = renderer.getScreenHeight() / 2;
    renderer.drawCenteredText(UI_10_FONT_ID, top - LEVEL_HEIGHT, tr(STR_SAVE_PROGRESS_FAILED));
    drawButtons(std::string(tr(STR_RETRY)) + "|" + tr(STR_EXIT), SIDE, top, renderer.getScreenWidth() - 2 * SIDE,
                LEVEL_HEIGHT, UI_12_FONT_ID);
  } else if (!ready) {
    renderer.drawCenteredText(UI_10_FONT_ID, renderer.getScreenHeight() / 2, tr(STR_FILE_OPEN_FAILED));
  } else if (menu) {
    drawMenu();
  } else {
    const auto g = board();
    renderer.drawCenteredText(UI_10_FONT_ID, g.messageY, game.frame.message);
    if (game.layout.clues) drawClues(g);
    drawCells(g);
    int y = g.toolsY;
    for (std::string_view rest = game.frame.tools; !rest.empty();) {
      const auto row = rest.substr(0, rest.find('/'));
      const int height = isWords(row) ? g.wordHeight : g.pitch;
      drawButtons(row, g.x, y, game.layout.columns * g.pitch, height, UI_12_FONT_ID);
      y += height + GAP;
      rest.remove_prefix(std::min(row.size() + 1, rest.size()));
    }
  }
  const bool playing = ready && !menu && !saveFailed;
  const bool clean = playing && ((newScreen && !display.isInverted()) || drawsUntilClean == 1);
  if (playing) drawsUntilClean = clean ? CLEAN_EVERY : drawsUntilClean - 1;
  if (clean || !playing) {
    renderer.displayBuffer(clean ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
    if (clean) display.beginTyping();
  } else {
    renderer.displayInPasses();
  }
  painted = true;
}
#endif
