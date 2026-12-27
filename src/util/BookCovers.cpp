#include "BookCovers.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Txt.h>
#include <Xtc.h>

#include <algorithm>
#include <mutex>
#include <vector>

#include "components/UITheme.h"

namespace book_covers {
namespace {
constexpr const char* CACHE_ROOT = "/.crosspoint";

// The Library makes covers in the background while it draws.
std::mutex failuresMutex;
std::vector<std::string> failures;

bool failed(const std::string& path) {
  std::lock_guard<std::mutex> lock(failuresMutex);
  return std::find(failures.begin(), failures.end(), path) != failures.end();
}

void rememberFailure(const std::string& path) {
  std::lock_guard<std::mutex> lock(failuresMutex);
  failures.push_back(path);
}
}  // namespace

// EPUB and XTC objects are too large for the task stack. Their constructors only derive cache paths.
std::string thumbTemplate(const std::string& bookPath) {
  if (failed(bookPath)) return {};
  if (FsHelpers::hasReflowableBookExtension(bookPath)) {
    if (const auto epub = makeUniqueNoThrow<Epub>(bookPath, CACHE_ROOT)) return epub->getThumbBmpPath();
    LOG_ERR("COVER", "OOM: EPUB thumbnail path");
  } else if (FsHelpers::hasXtcExtension(bookPath)) {
    if (const auto xtc = makeUniqueNoThrow<Xtc>(bookPath, CACHE_ROOT)) return xtc->getThumbBmpPath();
    LOG_ERR("COVER", "OOM: XTC thumbnail path");
  }
  return {};
}

State thumbState(const std::string& bookPath, const int height) {
  const std::string path = thumbTemplate(bookPath);
  if (path.empty()) return State::None;
  if (Storage.exists(UITheme::getCoverThumbPath(path, height).c_str())) return State::Ready;
  if (Txt::isTxtOrMd(bookPath) && Txt::findCompanionCoverImage(bookPath).empty()) {
    rememberFailure(bookPath);
    return State::None;
  }
  return State::Missing;
}

bool makeThumb(const std::string& bookPath, const int height) {
  HalPowerManager::Lock fullSpeed;  // an idle reader runs slowly
  bool made = false;
  if (FsHelpers::hasReflowableBookExtension(bookPath)) {
    auto epub = makeUniqueNoThrow<Epub>(bookPath, CACHE_ROOT);
    if (!epub) {
      LOG_ERR("COVER", "OOM: cover EPUB");
      return false;
    }
    if (Txt::isTxtOrMd(bookPath)) {
      epub->setupCacheDir();
      made = Txt::convertCoverImageToBmp(Txt::findCompanionCoverImage(bookPath), epub->getThumbBmpPath(height), height);
    } else {
      made = epub->generateThumbBmpFromSource(height);
    }
  } else if (FsHelpers::hasXtcExtension(bookPath)) {
    auto xtc = makeUniqueNoThrow<Xtc>(bookPath, CACHE_ROOT);
    if (!xtc) {
      LOG_ERR("COVER", "OOM: cover XTC");
      return false;
    }
    made = xtc->load() && xtc->generateThumbBmp(height);
  }
  if (!made) rememberFailure(bookPath);
  return made;
}

}  // namespace book_covers
