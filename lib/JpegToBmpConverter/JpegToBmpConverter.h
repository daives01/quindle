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
};
