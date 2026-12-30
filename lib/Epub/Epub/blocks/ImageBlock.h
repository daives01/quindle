#pragma once
#include <BufferedFile.h>
#include <HalMemory.h>

#include <atomic>
#include <memory>
#include <string>

#include "Block.h"

class ImageBlock final : public Block {
 public:
  ImageBlock(const std::string& imagePath, const std::string& srcPath, int16_t width, int16_t height);
  ~ImageBlock() override = default;

  int16_t getWidth() const { return width; }
  int16_t getHeight() const { return height; }

  bool hasValidCache() const;
  bool needsDecode() const;
  void renderPlaceholder(GfxRenderer& renderer, int x, int y) const;
  static void clearRenderFailures(bool onlyCached = false);
  static bool hasRenderFailures();

  // A page render draws its image up to ~13 times (BW double-refresh plus every
  // grayscale band pass), and each draw streams the whole .pxc off SD. The
  // first draw caches the pixel payload in PSRAM (falls back to streaming when it
  // doesn't fit); the reader calls this when the page
  // render completes so nothing stays resident between pages.
  static void releaseRenderCache();

  // Lazy extraction hook: the section build only header-probes images for their
  // dimensions; the file at imagePath is extracted out of the book on first
  // render, via this callback (function pointer + context, not std::function —
  // this is render-loop code). Registered by the reader activity that owns the
  // Epub, cleared on its exit.
  using ExtractFn = bool (*)(void* ctx, const char* srcPath, const char* destPath);
  // Reads the file into memory from malloc() instead. Null when there is no room for it.
  using LoadFn = uint8_t* (*)(void* ctx, const char* srcPath, size_t* size);
  static void setExtractor(void* ctx, ExtractFn fn, LoadFn load = nullptr);

  // What decoding needs, so that it can happen away from the page.
  struct Picture {
    std::string imagePath;
    std::string srcPath;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
  };
  struct Source {
    void* ctx = nullptr;
    ExtractFn extract = nullptr;
    LoadFn load = nullptr;
  };
  Picture picture(int x, int y) const { return {imagePath, srcPath, x, y, width, height}; }
  // Decodes for a later render(), which may happen meanwhile on another task and finds the picture whole or
  // not at all. Also draws on the canvas.
  static bool savePicture(GfxRenderer& canvas, const Picture& picture, const Source& source,
                          const std::atomic<bool>& cancelled);

  BlockType getType() override { return IMAGE_BLOCK; }
  bool isEmpty() override { return false; }

  void render(GfxRenderer& renderer, const int x, const int y);
  bool serialize(serialization::BufferedFileWriter& file);
  static std::unique_ptr<ImageBlock> deserialize(serialization::BufferedFileReader& file);

 private:
  std::string imagePath;
  std::string srcPath;  // book-internal source href; empty once known-extracted
  int16_t width;
  int16_t height;

  static bool decode(GfxRenderer& renderer, const Picture& picture, const Source& source, const std::string& cachePath,
                     HalMemory::PsramBuffer* replay, const std::atomic<bool>* cancelled);

  static Source bookSource;
};
