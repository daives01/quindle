#include "BookCovers.h"

#include <Arduino.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Txt.h>
#include <Xtc.h>

#include <algorithm>
#include <array>
#include <mutex>

#include "components/UITheme.h"

namespace book_covers {
namespace {
constexpr const char* CACHE_ROOT = "/.crosspoint";

// The Library makes covers in the background while it draws.
std::mutex failuresMutex;
struct Failure {
  size_t hash;
  uint32_t at;
};
std::array<Failure, 32> failures{};
size_t nextFailure = 0;

bool failed(const std::string& path) {
  std::lock_guard<std::mutex> lock(failuresMutex);
  const auto hash = std::hash<std::string>{}(path);
  const uint32_t now = millis();
  return std::any_of(failures.begin(), failures.end(),
                     [=](const Failure& f) { return f.hash == hash && now - f.at < 60000; });
}

void rememberFailure(const std::string& path) {
  std::lock_guard<std::mutex> lock(failuresMutex);
  failures[nextFailure++ % failures.size()] = {std::hash<std::string>{}(path), static_cast<uint32_t>(millis())};
}
}  // namespace

// Same identity as Epub::makeCachePath. Generation still validates the source and migrates legacy caches.
std::string thumbTemplate(const std::string& bookPath, uint32_t size, uint32_t modified) {
  if (!FsHelpers::hasEpubExtension(bookPath)) return thumbTemplate(bookPath);
  return std::string(CACHE_ROOT) + "/epub_" + std::to_string(std::hash<std::string>{}(bookPath)) + "_" +
         std::to_string(size) + "_" + std::to_string(modified) + "/thumb_[HEIGHT].bmp";
}

std::string thumbTemplate(const std::string& bookPath) {
  if (FsHelpers::hasReflowableBookExtension(bookPath)) {
    if (Txt::isTxtOrMd(bookPath) && failed(bookPath)) return {};
    if (const auto epub = makeUniqueNoThrow<Epub>(bookPath, CACHE_ROOT)) {
      auto path = epub->getThumbBmpPath();
      if (path.empty()) rememberFailure(bookPath);
      return path;
    }
    LOG_ERR("COVER", "OOM: EPUB thumbnail path");
  } else if (FsHelpers::hasXtcExtension(bookPath)) {
    if (const auto xtc = makeUniqueNoThrow<Xtc>(bookPath, CACHE_ROOT)) return xtc->getThumbBmpPath();
    LOG_ERR("COVER", "OOM: XTC thumbnail path");
  }
  return {};
}

State thumbState(const std::string& bookPath, const int height) {
  const std::string path = thumbTemplate(bookPath);
  return resolvedState(bookPath, path.empty() ? path : UITheme::getCoverThumbPath(path, height));
}

State resolvedState(const std::string&, const std::string& thumbPath, HalFile* opened) {
  if (thumbPath.empty()) return State::None;
  auto file = Storage.open(thumbPath.c_str());
  if (file) {
    if (!file.fileSize64()) return State::None;
    if (opened) *opened = std::move(file);
    return State::Ready;
  }
  if (failed(thumbPath)) return State::None;
  return State::Missing;
}

bool makeThumb(const std::string& bookPath, const int height, std::string* generatedTemplate) {
  std::string resolved;
  HalPowerManager::Lock fullSpeed;  // an idle reader runs slowly
  bool made = false;
  if (FsHelpers::hasReflowableBookExtension(bookPath)) {
    auto epub = makeUniqueNoThrow<Epub>(bookPath, CACHE_ROOT);
    if (!epub) {
      LOG_ERR("COVER", "OOM: cover EPUB");
      return false;
    }
    resolved = epub->getThumbBmpPath();
    made = epub->generateThumbBmpFromSource(height);
  } else if (FsHelpers::hasXtcExtension(bookPath)) {
    auto xtc = makeUniqueNoThrow<Xtc>(bookPath, CACHE_ROOT);
    if (!xtc) {
      LOG_ERR("COVER", "OOM: cover XTC");
      return false;
    }
    resolved = xtc->getThumbBmpPath();
    made = xtc->load() && xtc->generateThumbBmp(height);
  }
  if (resolved.empty()) return false;
  const auto path = UITheme::getCoverThumbPath(resolved, height);
  if (!made)
    rememberFailure(path);
  else
    made = resolvedState(bookPath, path) == State::Ready;
  if (made && generatedTemplate) *generatedTemplate = std::move(resolved);
  return made;
}

}  // namespace book_covers
