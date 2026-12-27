#include "ClippingScreen.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <esp_random.h>

#include <algorithm>
#include <string>
#include <vector>

#include "ClippingStore.h"
#include "fontIds.h"

namespace clippingscreen {
namespace {

constexpr int SIDE = 48;
constexpr int GAP = 24;
constexpr int TITLE_LINES = 2;

// A book is as likely as its number of clippings.
bool pick(ClippingBook& book, std::string& text) {
  const std::vector<ClippingBook> books = ClippingStore::books();
  uint32_t total = 0;
  for (const ClippingBook& candidate : books) total += candidate.count;
  if (total == 0) return false;
  uint32_t index = esp_random() % total;
  for (const ClippingBook& candidate : books) {
    if (index >= candidate.count) {
      index -= candidate.count;
      continue;
    }
    book = candidate;
    ClippingStore store;
    return store.loadForBook(book.path, book.title, book.author, "epub") && store.readClippingText(index, text) &&
           !text.empty();
  }
  return false;
}

}  // namespace

bool draw(const GfxRenderer& renderer) {
  ClippingBook book;
  std::string text;
  if (!pick(book, text)) return false;
  std::replace_if(text.begin(), text.end(), [](const char c) { return c == '\n' || c == '\r' || c == '\t'; }, ' ');

  const int width = renderer.getScreenWidth() - 2 * SIDE;
  const int height = renderer.getScreenHeight();
  const int line = renderer.getLineHeight(NOTOSANS_16_FONT_ID);
  const int titleLine = renderer.getLineHeight(UI_12_FONT_ID);
  const int authorLine = renderer.getLineHeight(UI_10_FONT_ID);
  if (book.title.empty()) book.title = FsHelpers::getFileNameWithoutExtension(book.path);
  const auto title = renderer.wrappedText(UI_12_FONT_ID, book.title.c_str(), width, TITLE_LINES, EpdFontFamily::BOLD);
  const int below = GAP + static_cast<int>(title.size()) * titleLine + (book.author.empty() ? 0 : authorLine);
  const auto lines =
      renderer.wrappedText(NOTOSANS_16_FONT_ID, text.c_str(), width, std::max(1, (height - 2 * SIDE - below) / line));

  renderer.clearScreen();
  int y = (height - static_cast<int>(lines.size()) * line - below) / 2;
  for (const std::string& row : lines) {
    renderer.drawText(NOTOSANS_16_FONT_ID, SIDE, y, row.c_str());
    y += line;
  }
  y += GAP;
  for (const std::string& row : title) {
    renderer.drawText(UI_12_FONT_ID, SIDE, y, row.c_str(), true, EpdFontFamily::BOLD);
    y += titleLine;
  }
  if (!book.author.empty()) {
    renderer.drawText(UI_10_FONT_ID, SIDE, y,
                      renderer.truncatedText(UI_10_FONT_ID, book.author.c_str(), width).c_str());
  }
  return true;
}

}  // namespace clippingscreen
