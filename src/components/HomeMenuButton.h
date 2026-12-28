#pragma once

#include "NavBar.h"

class GfxRenderer;

// The menu button in the top right corner of the four screens of the bottom bar.
namespace homemenu {
constexpr int ICON_SIZE = 32;
// From one header icon's centre to the next.
constexpr int PITCH = 64;

constexpr bool shownOn(const NavTab tab) { return tab > NavTab::Other; }
int centerX(const GfxRenderer& renderer);
int centerY();
void draw(const GfxRenderer& renderer);
// The touch target reaches the corner of the screen and the bottom of the header.
bool contains(const GfxRenderer& renderer, int x, int y);
}  // namespace homemenu
