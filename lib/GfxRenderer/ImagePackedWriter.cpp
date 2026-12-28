#include "ImagePackedWriter.h"

#if CROSSPOINT_ACCELERATED_IMAGES
#include <Logging.h>
#include <Memory.h>

#include <array>
#include <cstring>

#include "ImagePackedBand.h"

namespace imagePacked {
namespace {
// Each nibble holds four consecutive bits from one plane.
constexpr auto splitPlanes(bool reverse) {
  std::array<uint8_t, 256> split{};
  for (int value = 0; value < 256; ++value)
    for (int i = 0; i < 4; ++i) {
      const int shift = reverse ? 3 - i : i;
      split[value] |= (((value >> (2 * i)) & 1) << (4 + shift)) | (((value >> (2 * i + 1)) & 1) << shift);
    }
  return split;
}
}  // namespace

void drawLandscape(const uint8_t* row, int first, int end, uint8_t* dst, int x, int step, glyphBitmap::Plane plane,
                   bool absolute, bool transparent) {
  static constexpr auto forward = splitPlanes(false);
  static constexpr auto backward = splitPlanes(true);
  const auto& split = step > 0 ? forward : backward;
  int px = x + first * step;
  const auto edge = [&] {
    const int level = (row[first / 4] >> (6 - 2 * (first & 3))) & 3;
    if (!transparent || level != 3)
      imagePlane::merge(dst[px / 8], -(level & 1), -(level >> 1), 0x80 >> (px & 7), plane, absolute);
    ++first;
    px += step;
  };
  while (first < end && (px & 7) != (step > 0 ? 0 : 7)) edge();

  const int shift = (first & 3) * 2;
  for (; first + 8 <= end; first += 8, px += 8 * step) {
    const auto* src = row + first / 4;
    uint16_t pair = (src[0] << 8) | src[1];
    if (shift) pair = (pair << shift) | (src[2] >> (8 - shift));
    const uint8_t a = split[step > 0 ? pair >> 8 : pair & 255];
    const uint8_t b = split[step > 0 ? pair & 255 : pair >> 8];
    const uint8_t low = (a & 0xf0) | (b >> 4);
    const uint8_t high = (a << 4) | (b & 15);
    imagePlane::merge(dst[px / 8], low, high, transparent ? ~(low & high) : 0xff, plane, absolute);
  }
  while (first < end) edge();
}

Writer::Writer(const glyphBitmap::Target& target, int width, int first, int end, int top, int bottom,
               glyphBitmap::Plane plane, bool absolute, bool whiteAsTransparent, bool enabled)
    : target(target),
      width(width),
      first(first),
      end(end),
      top(top),
      bottom(bottom),
      plane(plane),
      absolute(absolute),
      whiteAsTransparent(whiteAsTransparent),
      stride(0) {
  if (!enabled || !target.buffer || width <= 0 || width > 2048) return;
  this->first = std::max(0, first);
  this->end = std::min(width, end);
  if ((target.frame.dxX == 1 || target.frame.dxX == -1) && target.frame.dxY == 0 && target.frame.dyX == 0 &&
      (target.frame.dyY == 1 || target.frame.dyY == -1)) {
    glyphBitmap::clipAxis(target.frame.x, target.frame.dxX, 0, target.width, this->first, this->end);
    landscape = this->first < this->end && top < bottom;
    return;
  }
  if (target.frame.dxX != 0 || (target.frame.dxY != 1 && target.frame.dxY != -1) ||
      (target.frame.dyX != 1 && target.frame.dyX != -1) || target.frame.dyY != 0)
    return;
  stride = (width + 3) / 4;
  glyphBitmap::clipAxis(target.frame.y, target.frame.dxY, target.originY, target.originY + target.rows, this->first,
                        this->end);
  if (this->first >= this->end || top >= bottom) return;
  const size_t bytes = static_cast<size_t>(stride) * 8;
  storage = makeUniqueNoThrow<uint8_t[]>(bytes);
  if (!storage) LOG_ERR("GFX", "Packed image rows OOM (%u bytes); using pixel output", static_cast<unsigned>(bytes));
}

Writer::~Writer() { flush(); }

bool Writer::writeRow(const uint8_t* row, int screenY) {
  if (!isActive()) return false;
  if (screenY < top || screenY >= bottom) return true;
  if (landscape) {
    const int localY = target.frame.y + screenY * target.frame.dyY - target.originY;
    if (localY >= 0 && localY < target.rows)
      drawLandscape(row, first, end, target.buffer + localY * target.stride, target.frame.x, target.frame.dxX, plane,
                    absolute, whiteAsTransparent);
    return true;
  }
  const int physicalX = target.frame.x + screenY * target.frame.dyX;
  if (physicalX < 0 || physicalX >= target.width) return true;
  const int nextByte = physicalX / 8;
  if (valid && nextByte != byte) flush();
  byte = nextByte;
  const int lane = physicalX & 7;
  memcpy(storage.get() + lane * stride, row, stride);
  valid |= 0x80u >> lane;
  if (valid == 0xff) flush();
  return true;
}

void Writer::flush() {
  if (!valid) return;
  const int localY = target.frame.y + first * target.frame.dxY - target.originY;
  drawStridedBand(storage.get(), stride, valid, {width, first, end},
                  {target.buffer + static_cast<size_t>(localY) * target.stride + byte, target.stride * target.frame.dxY,
                   plane, absolute},
                  whiteAsTransparent ? WhitePixels::KeepBackground : WhitePixels::Draw);
  valid = 0;
}
}  // namespace imagePacked
#endif
