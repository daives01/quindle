#include "NavBar.h"

#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>

#include "UITheme.h"
#include "activities/ActivityManager.h"
#include "fontIds.h"
#include "icons/apps.h"
#include "icons/home.h"
#include "icons/library.h"
#include "icons/transfer.h"

namespace navbar {
namespace {
constexpr int ICON_SIZE = 32;
constexpr int ICON_TOP = 15;
constexpr int NAME_GAP = 6;

struct Tab {
  NavTab tab;
  const uint8_t* icon;
  StrId name;
};
constexpr Tab TABS[] = {
    {NavTab::Home, HomeIcon, StrId::STR_EOB_HOME},
    {NavTab::Library, LibraryIcon, StrId::STR_LIBRARY},
#ifdef READER_PUZZLES
    {NavTab::Apps, AppsIcon, StrId::STR_APPS},
#endif
    {NavTab::Transfer, TransferIcon, StrId::STR_TRANSFER},
};
constexpr int COUNT = sizeof(TABS) / sizeof(TABS[0]);

// The tabs share the width between the rounded corners.
Rect tabRow(const GfxRenderer& renderer) {
  const Rect area = UITheme::getContentArea(renderer);
  const int side =
      std::max<int>(BoardConfig::ACTIVE.cornerRadius, UITheme::getInstance().getMetrics().headerSidePadding);
  const int left = std::max(area.x, side);
  const int right = std::max(renderer.getScreenWidth() - area.x - area.width, side);
  return Rect{left, 0, renderer.getScreenWidth() - left - right, HEIGHT};
}
}  // namespace

int height() { return BoardConfig::hasTouch() && UITheme::getInstance().hasCoverGridHome() ? HEIGHT : 0; }

int top(const GfxRenderer& renderer) {
  const Rect area = UITheme::getContentArea(renderer);
  return area.y + area.height - UITheme::getInstance().getMetrics().buttonHintsHeight - HEIGHT;
}

void draw(const GfxRenderer& renderer, const int top, const NavTab current, const NavTab cursor) {
  const Rect row = tabRow(renderer);
  renderer.fillRect(0, top, renderer.getScreenWidth(), 2);
  for (int i = 0; i < COUNT; ++i) {
    const int left = row.x + row.width * i / COUNT;
    const int width = row.x + row.width * (i + 1) / COUNT - left;
    const bool here = TABS[i].tab == current;
    const auto style = here ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const char* name = I18N.get(TABS[i].name);
    const int nameY = top + ICON_TOP + ICON_SIZE + NAME_GAP;
    if (here) renderer.fillRect(left + width / 2 - 28, top, 56, 5);
    renderer.drawIcon(TABS[i].icon, left + (width - ICON_SIZE) / 2, top + ICON_TOP, ICON_SIZE);
    const int nameWidth = renderer.getTextWidth(UI_10_FONT_ID, name, style);
    renderer.drawText(UI_10_FONT_ID, left + (width - nameWidth) / 2, nameY, name, true, style);
    if (TABS[i].tab == cursor) {
      renderer.fillRect(left + (width - nameWidth) / 2, nameY + renderer.getLineHeight(UI_10_FONT_ID), nameWidth, 2);
    }
  }
}

NavTab tabAt(const GfxRenderer& renderer, const int x, const int y) {
  if (height() == 0 || y < top(renderer)) return NavTab::None;
  const Rect row = tabRow(renderer);
  if (x < row.x || x >= row.x + row.width) return NavTab::Other;
  return TABS[(x - row.x) * COUNT / row.width].tab;
}
}  // namespace navbar
