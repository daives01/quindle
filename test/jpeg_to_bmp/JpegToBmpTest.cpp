#include <HalStorage.h>
#include <JpegToBmpConverter.h>
#include <Print.h>
#include <gtest/gtest.h>

#include <vector>

#include "HalfBlackJpeg.h"

namespace {
class Output final : public Print {
 public:
  std::vector<uint8_t> bytes;
  size_t write(uint8_t value) override { return write(&value, 1); }
  size_t write(const uint8_t* data, size_t count) override {
    bytes.insert(bytes.end(), data, data + count);
    return count;
  }
};

// Checks the size and that the left half is black and the right half white, apart from the edge between them.
void expectHalfBlack(const std::vector<uint8_t>& bmp, const int width, const int height) {
  constexpr size_t HEADER = 62;
  const size_t stride = (width + 31) / 32 * 4;
  ASSERT_EQ(bmp.size(), HEADER + stride * height);
  EXPECT_EQ(bmp[18] | bmp[19] << 8, width);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      if (x > width / 2 - 4 && x < width / 2 + 4) continue;
      const bool white = bmp[HEADER + y * stride + x / 8] >> (7 - x % 8) & 1;
      ASSERT_EQ(white, x > width / 2) << x << "," << y;
    }
  }
}

std::vector<uint8_t> convert(const int width, const int height) {
  std::vector<uint8_t> jpeg(std::begin(HALF_BLACK_JPEG), std::end(HALF_BLACK_JPEG));
  Output output;
  EXPECT_TRUE(JpegToBmpConverter::jpegDataTo1BitBmpStreamWithSize(jpeg.data(), jpeg.size(), output, width, height));
  return output.bytes;
}
}  // namespace

// 403x597 fills no whole number of decoder blocks at either size.
TEST(JpegToBmpTest, SmallThumbnailDecodesAtQuarterSize) { expectHalfBlack(convert(60, 90), 60, 90); }

TEST(JpegToBmpTest, LargerThumbnailDecodesAtFullSize) { expectHalfBlack(convert(200, 297), 200, 297); }

TEST(JpegToBmpTest, RejectsDataThatIsNotAJpeg) {
  std::vector<uint8_t> data(200, 7);
  Output output;
  EXPECT_FALSE(JpegToBmpConverter::jpegDataTo1BitBmpStreamWithSize(data.data(), data.size(), output, 60, 90));
}
