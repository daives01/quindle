#pragma once

#include <cstdint>

class GfxRenderer;

// Other shows the bar without a current tab. None shows no bar.
enum class NavTab : uint8_t { None, Other, Home, Library, Apps, Transfer };

// The bar along the bottom of Home and of the screens one step away from it.
namespace navbar {
constexpr int HEIGHT = 96;
// The room other screens than Home leave for it: none on readers without touch or with another home layout.
int height();
// The top of the bar on those screens.
int top(const GfxRenderer& renderer);
// The current tab has a bold name and a mark on the top line; the button cursor is a line below the name.
void draw(const GfxRenderer& renderer, int top, NavTab current, NavTab cursor = NavTab::None);
// Other for a tap on the bar that is on no tab.
NavTab tabAt(const GfxRenderer& renderer, int x, int y);
}  // namespace navbar
