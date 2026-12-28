/**
 * Xtc.h
 *
 * Main XTC ebook class for CrossPoint Reader
 * Provides EPUB-like interface for XTC file handling
 */

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Xtc/XtcParser.h"
#include "Xtc/XtcTypes.h"

/**
 * XTC Ebook Handler
 *
 * Handles XTC file loading, page access, and cover image generation.
 * Interface is designed to be similar to Epub class for easy integration.
 */
class Xtc {
  std::string filepath;
  std::string cachePath;
  std::unique_ptr<xtc::XtcParser> parser;
  bool loaded;

  static std::string legacyPath(const std::string& path, const std::string& cacheDir) {
    return cacheDir + "/xtc_" + std::to_string(std::hash<std::string>{}(path));
  }

 public:
  explicit Xtc(std::string filepath, const std::string& cacheDir) : filepath(std::move(filepath)), loaded(false) {
    cachePath = makeCachePath(this->filepath, cacheDir, this->filepath);
    // Keep progress from path-only caches on upgrade.
    const auto legacy = legacyPath(this->filepath, cacheDir);
    if (cachePath != legacy && !Storage.exists(cachePath.c_str()) && Storage.exists(legacy.c_str()) &&
        !Storage.rename(legacy.c_str(), cachePath.c_str())) {
      cachePath = legacy;
    }
  }

  static std::string makeCachePath(const std::string& path, const std::string& cacheDir,
                                   const std::string& identitySourcePath) {
    const auto base = legacyPath(path, cacheDir);
    HalFile source;
    if (!Storage.openFileForRead("XTC", identitySourcePath, source)) return base;
    return base + "_" + std::to_string(source.fileSize64()) + "_" + std::to_string(source.modificationTime());
  }
  ~Xtc() = default;

  /**
   * Load XTC file
   * @return true on success
   */
  bool load();

  /**
   * Clear cached data
   * @return true on success
   */
  bool clearCache() const;

  /**
   * Setup cache directory
   */
  void setupCacheDir() const;

  // Path accessors
  const std::string& getCachePath() const { return cachePath; }

  // Metadata
  std::string getTitle() const;
  std::string getAuthor() const;
  bool hasChapters() const;
  const std::vector<xtc::ChapterInfo>& getChapters();

  // Cover image support (for sleep screen)
  std::string getCoverBmpPath() const;
  bool generateCoverBmp() const;
  // Thumbnail support (for Continue Reading card)
  std::string getThumbBmpPath() const;
  std::string getThumbBmpPath(int height) const;
  bool generateThumbBmp(int height) const;

  // Page access
  uint32_t getPageCount() const;
  uint16_t getPageWidth() const;
  uint16_t getPageHeight() const;
  uint8_t getBitDepth() const;  // 1 = XTC (1-bit), 2 = XTCH (2-bit)

  /**
   * Load page bitmap data
   * @param pageIndex Page index (0-based)
   * @param buffer Output buffer
   * @param bufferSize Buffer size
   * @return Number of bytes read
   */
  size_t loadPage(uint32_t pageIndex, uint8_t* buffer, size_t bufferSize) const;

  // Progress calculation
  uint8_t calculateProgress(uint32_t currentPage) const;

  // Error information
  xtc::XtcError getLastError() const;
};
