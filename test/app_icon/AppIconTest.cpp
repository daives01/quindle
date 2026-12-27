#include <gtest/gtest.h>

#include <cstring>

#include "AppIcon.h"

// The same turn as GfxRenderer::drawIcon(): bitmap row r, column c is drawn at x = 31 - r, y = c.
TEST(AppIcon, FirmwareIconIsTurnedUpright) {
  uint8_t bitmap[32 * 4];
  std::memset(bitmap, 0xFF, sizeof(bitmap));
  bitmap[2 * 4 + 1] = 0xEF;  // row 2, column 11
  AppIcon icon;
  icon.fromBitmap(bitmap);
  ASSERT_EQ(icon.size, 32);
  for (int y = 0; y < 32; ++y) EXPECT_EQ(icon.rows[y], y == 11 ? uint32_t{1} << 29 : 0u) << y;
}
