#pragma once
#include "GlyphBitmap.h"
namespace glyphBitmap {
// Only immutable built-in faces can use this cache. The index selects a slot
// and the face and physical rotation distinguish aliases of the same glyph.
struct Masks {
  const uint8_t* face = nullptr;
  uint32_t index;
  int dx, dy;
  uint32_t bits[3][32];  // One word per physical row and plane, MSB first.

  bool draw(const uint8_t* font, uint32_t glyph, const uint8_t* bitmap, int width, int height, const Target& target,
            Clip clip, Plane plane, bool state, uint8_t* second) {
    const Frame& f = target.frame;
    const int w = f.dxX ? width : height, h = f.dxX ? height : width;
    const int x = f.x - (f.dxX + f.dyX < 0 ? w - 1 : 0);
    const int y = f.y - (f.dxY + f.dyY < 0 ? h - 1 : 0) - target.originY;
    // Leave room for up to seven bits of destination alignment. Partial glyphs use the scalar path.
    if (w < 1 || w > 25 || h < 1 || h > 32 || x < 0 || x + w > target.width || y < 0 || y + h > target.rows ||
        clip.left > 0 || clip.top > 0 || clip.right < width || clip.bottom < height)
      return false;
    if (face != font || index != glyph || dx != f.dxX || dy != f.dxY) {
      face = font;
      index = glyph;
      dx = f.dxX;
      dy = f.dxY;
      // Walk the packed source in physical row order.
      const int stepX = f.dxX + f.dyX * width, stepY = f.dxY + f.dyY * width;
      int start = (stepX < 0 ? -(w - 1) * stepX : 0) + (stepY < 0 ? -(h - 1) * stepY : 0);
      for (int r = 0; r < h; ++r, start += stepY) {
        uint32_t bw = 0, lsb = 0, msb = 0;
        int pos = start;
        for (int c = 0; c < w; ++c, pos += stepX) {
          const int ink = (bitmap[pos / 4] >> (6 - 2 * (pos & 3))) & 3;
          const uint32_t bit = 0x80000000u >> c;
          if (ink) bw |= bit;
          if (ink == 2) lsb |= bit;
          if (ink == 1 || ink == 2) msb |= bit;
        }
        bits[0][r] = bw;
        bits[1][r] = lsb;
        bits[2][r] = msb;
      }
    }
    const auto paintRows = [&](uint8_t* buffer, Plane p) {
      const int shift = x & 7;
      const int bytes = (shift + w + 7) / 8;
      for (int r = 0; r < h; ++r) {
        auto* row = buffer + (y + r) * target.stride + x / 8;
        uint32_t mask = bits[static_cast<int>(p)][r] >> shift;
        for (int b = 0; b < bytes; ++b, mask <<= 8) {
          if (p == Plane::BW && state)
            row[b] &= ~(mask >> 24);
          else
            row[b] |= mask >> 24;
        }
      }
    };
    paintRows(target.buffer, plane);
    if (second) paintRows(second, plane == Plane::BW ? Plane::BW : Plane::GrayMSB);
    return true;
  }
};
}  // namespace glyphBitmap
