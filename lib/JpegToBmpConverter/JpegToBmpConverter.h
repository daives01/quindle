#pragma once

#include <HalStorage.h>

class JPEGDEC;
class Print;
class ZipFile;

class JpegToBmpConverter {
  static bool jpegFileToBmpStreamInternal(HalFile& jpegFile, Print& bmpOut, int targetWidth, int targetHeight,
                                          bool oneBit, bool crop = true, bool originalThresholds = false);
  static bool convert(JPEGDEC& jpeg, Print& bmpOut, int targetWidth, int targetHeight, bool oneBit, bool crop,
                      bool originalThresholds);

 public:
  static bool jpegFileToBmpStream(HalFile& jpegFile, Print& bmpOut, bool crop = true, bool originalThresholds = false);
  // Convert to 1-bit BMP (black and white only, no grays) for fast home screen rendering
  static bool jpegFileTo1BitBmpStreamWithSize(HalFile& jpegFile, Print& bmpOut, int targetMaxWidth,
                                              int targetMaxHeight);
  // The same from a JPEG in memory.
  static bool jpegDataTo1BitBmpStreamWithSize(uint8_t* jpegData, size_t size, Print& bmpOut, int targetMaxWidth,
                                              int targetMaxHeight);

  // A small cover is a quarter-size gray copy of a JPEG, from which thumbnails come out the same as from the JPEG:
  // "QGC1", the JPEG's width and height as uint16_t, then the gray rows.
  // Whether a thumbnail this large can be made from one.
  static bool smallCoverFits(uint8_t* jpegData, size_t size, int targetMaxWidth, int targetMaxHeight);
  static bool smallCoverFits(HalFile& smallCover, int targetMaxWidth, int targetMaxHeight);
  static bool jpegDataToSmallCover(uint8_t* jpegData, size_t size, Print& out);
  static bool smallCoverTo1BitBmpStreamWithSize(HalFile& smallCover, Print& bmpOut, int targetMaxWidth,
                                                int targetMaxHeight);
};
