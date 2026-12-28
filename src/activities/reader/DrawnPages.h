#pragma once

#include <Epub/FootnoteEntry.h>
#include <Epub/PageLink.h>
#include <HalMemory.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

// A page of the open chapter as it goes to the panel, but without the status bar, which can
// change while the page waits.
struct DrawnPage {
  int number = -1;
  uint32_t lastUse = 0;
  uint32_t visibleTextOffset = 0;
  std::vector<FootnoteEntry> footnotes;
  std::vector<PageLink> links;
  bool marked = false;
  bool picture = false;           // shown directly: its gray planes hold the whole page, not only the grays
  HalMemory::PsramBuffer planes;  // black and white, then the low and high gray plane

  uint8_t* plane(const int index, const size_t bytes) const { return planes.get() + index * bytes; }
};

// The page on screen and its neighbors, kept in PSRAM so a turn does not wait for drawing.
class DrawnPages {
 public:
  // Everything besides its text that decides how a page looks.
  struct Look {
    uint32_t layout = 0;
    uint32_t marks = 0;
    int marginTop = 0;
    int marginLeft = 0;
    int pageCount = 0;
    uint8_t orientation = 0;
    bool gray = false;
    bool pictures = false;  // pages with pictures are drawn too
    bool direct = false;    // their pictures have grays; otherwise they are dithered
    bool inverted = false;
    bool operator==(const Look&) const = default;
  };

  void clear() {
    for (auto& page : pages) page.number = -1;
  }

  // Drops every page drawn with another look.
  void setLook(const Look& now) {
    if (now == look) return;
    look = now;
    clear();
  }
  const Look& currentLook() const { return look; }

  bool has(const int number) const {
    return number >= 0 &&
           std::any_of(pages.begin(), pages.end(), [&](const DrawnPage& page) { return page.number == number; });
  }

  DrawnPage* find(const int number) {
    if (number < 0) return nullptr;
    for (auto& page : pages) {
      if (page.number != number) continue;
      page.lastUse = ++uses;
      return &page;
    }
    return nullptr;
  }

  // The page used longest ago, emptied. Null when there is no memory for it.
  DrawnPage* claim(const size_t planeBytes) {
    auto& page = *std::min_element(pages.begin(), pages.end(), [](const DrawnPage& a, const DrawnPage& b) {
      return (a.number < 0 ? 0 : a.lastUse) < (b.number < 0 ? 0 : b.lastUse);
    });
    page.number = -1;
    if (!page.planes) page.planes = HalMemory::allocatePsram(3 * planeBytes);
    if (!page.planes) return nullptr;
    page.lastUse = ++uses;
    return &page;
  }

 private:
  std::array<DrawnPage, 3> pages;
  Look look;
  uint32_t uses = 0;
};
