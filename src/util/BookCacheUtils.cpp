#include "BookCacheUtils.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <LibraryBuilder.h>
#include <Logging.h>
#include <Xtc.h>
#include <strings.h>

#include <cstring>

#include "BookmarkUtil.h"
#include "ClippingStore.h"
#include "CrossPointState.h"
#include "RecentBooksStore.h"
#include "sync/SyncEngine.h"

namespace {
std::string getBookCachePath(const std::string& path) {
  if (FsHelpers::hasReflowableBookExtension(path)) {
    return Epub::findCachePath(path, "/.crosspoint");
  }
  if (FsHelpers::hasXtcExtension(path)) {
    return Xtc(path, "/.crosspoint").getCachePath();
  }
  return "";
}
}  // namespace

bool isBookCacheDirectoryName(const char* name) {
  if (!name) {
    return false;
  }

  constexpr char EPUB_PREFIX[] = "epub_";
  constexpr char TXT_PREFIX[] = "txt_";
  constexpr char XTC_PREFIX[] = "xtc_";

  return strncmp(name, EPUB_PREFIX, std::size(EPUB_PREFIX) - 1) == 0 ||
         strncmp(name, TXT_PREFIX, std::size(TXT_PREFIX) - 1) == 0 ||
         strncmp(name, XTC_PREFIX, std::size(XTC_PREFIX) - 1) == 0;
}

void clearBookCache(const std::string& path) {
  const std::string cachePath = getBookCachePath(path);
  if (cachePath.empty()) return;
  RECENT_BOOKS.removeByPath(path);
  if (Storage.exists(cachePath.c_str()) && !Storage.removeDir(cachePath.c_str())) {
    LOG_ERR("BookCache", "Failed to clear cache: %s", cachePath.c_str());
  }
  LOG_DBG("BookCache", "Done checking metadata cache for: %s", path.c_str());
}

void sleepImageChanged(const char* path) {
  while (path[0] == '/' && path[1] == '/') ++path;
  // FAT names are case-insensitive.
  if (strcasecmp(path, "/sleep.bmp") != 0 && strncasecmp(path, "/sleep/", 7) != 0 &&
      strncasecmp(path, "/.sleep/", 8) != 0) {
    return;
  }
  auto dir = Storage.open("/.crosspoint");
  if (!dir || !dir.isDirectory()) return;
  char cachePath[64] = "/.crosspoint/";
  constexpr size_t DIR_LEN = 13;
  char* const name = cachePath + DIR_LEN;
  for (auto entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    name[0] = '\0';
    entry.getName(name, sizeof(cachePath) - DIR_LEN);
    entry.close();
    // Only sleep_<key>.bmp: sleep_frame.bin must stay.
    const size_t len = strlen(name);
    if (len > 4 && strncmp(name, "sleep_", 6) == 0 && strcmp(name + len - 4, ".bmp") == 0) Storage.remove(cachePath);
  }
}

bool removeBookFile(const std::string& path) {
  const std::string cachePath = getBookCachePath(path);
  if (!Storage.remove(path.c_str())) return false;
  if (library::isLibraryBookFile(path)) library::markLibraryIndexDirty();
  RECENT_BOOKS.removeByPath(path);
  sleepImageChanged(path.c_str());
  // A leftover licence would keep the name taken when the book is borrowed again.
  for (const char* suffix : {".key", ".rights", ".meta.json"}) {
    const std::string sidecar = path + suffix;
    if (Storage.exists(sidecar.c_str()) && !Storage.remove(sidecar.c_str())) {
      LOG_ERR("BookCache", "Failed to remove %s", sidecar.c_str());
    }
  }
  if (!cachePath.empty() && Storage.exists(cachePath.c_str()) && !Storage.removeDir(cachePath.c_str())) {
    LOG_ERR("BookCache", "Failed to clear cache after deleting book: %s", cachePath.c_str());
  }
  return ClippingStore::deleteForFilePath(path, "epub");
}

bool moveBookFile(const std::string& from, const std::string& to) {
  const std::string oldCachePath = getBookCachePath(from);
  if (!ClippingStore::moveBook(from, to)) return false;

  // The book is in place now, so a failure below only loses what it names.
  std::string cachePath = oldCachePath;
  if (!oldCachePath.empty() && Storage.exists(oldCachePath.c_str())) {
    // Sections store image paths inside the old folder. Rebuilt ones restore the position.
    const std::string sections = oldCachePath + "/sections";
    if (Storage.exists(sections.c_str())) Storage.removeDir(sections.c_str());
    const std::string newCachePath = getBookCachePath(to);
    if (Storage.exists(newCachePath.c_str())) Storage.removeDir(newCachePath.c_str());
    if (Storage.rename(oldCachePath.c_str(), newCachePath.c_str())) {
      cachePath = newCachePath;
    } else {
      LOG_ERR("BookCache", "Failed to move %s -> %s", oldCachePath.c_str(), newCachePath.c_str());
    }
  }

  const std::string oldBookmarks =
      FsHelpers::hasReflowableBookExtension(from) ? BookmarkUtil::existingBookmarkPath(from) : "";
  const std::string newBookmarks = BookmarkUtil::getBookmarkPath(to);
  if (!oldBookmarks.empty() && oldBookmarks != newBookmarks && Storage.exists(oldBookmarks.c_str()) &&
      (Storage.exists(newBookmarks.c_str()) || !Storage.rename(oldBookmarks.c_str(), newBookmarks.c_str()))) {
    LOG_ERR("BookCache", "Failed to move %s -> %s", oldBookmarks.c_str(), newBookmarks.c_str());
  }

  RECENT_BOOKS.updatePath(from, to, oldCachePath, cachePath);
  syncEngine::sleepBookMoved(from, to);
  if (APP_STATE.openEpubPath == from) {
    APP_STATE.openEpubPath = to;
    APP_STATE.saveToFile();
  }
  library::markLibraryIndexDirty();
  return true;
}
