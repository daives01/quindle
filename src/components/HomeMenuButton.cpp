#include "HomeMenuButton.h"

#include <BoardConfig.h>
#include <GfxRenderer.h>

#include <algorithm>

#include "UITheme.h"
#include "icons/menu.h"

namespace homemenu {
namespace {
int headerBottom() {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return metrics.topPadding + metrics.headerHeight;
}
}  // namespace

// The icon ends where the battery does on a header that has it on the right.
int centerX(const GfxRenderer& renderer) {
  int top, right, bottom, left;
  renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
  const int corner = std::max(0, BoardConfig::ACTIVE.cornerRadius - std::min(left, right));
  return renderer.getScreenWidth() - right - BaseTheme::headerStatusInset() - corner - ICON_SIZE / 2;
}

int centerY() { return headerBottom() / 2 - 4; }

void draw(const GfxRenderer& renderer) {
  renderer.drawIcon(MenuIcon, centerX(renderer) - ICON_SIZE / 2, centerY() - ICON_SIZE / 2, ICON_SIZE);
}

bool contains(const GfxRenderer& renderer, const int x, const int y) {
  constexpr int REACH = 40;
  return x >= centerX(renderer) - REACH && y < headerBottom();
}
}  // namespace homemenu
