#pragma once

class GfxRenderer;

// The sleep screen with a random clipping.
namespace clippingscreen {

// Draws without updating the panel. False when there is no clipping.
bool draw(const GfxRenderer& renderer);

}  // namespace clippingscreen
