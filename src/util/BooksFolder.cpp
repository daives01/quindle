#include "BooksFolder.h"

#include <HalStorage.h>
#include <LibraryBuilder.h>
#include <Logging.h>

#include <cstring>

#include "CrossPointSettings.h"

namespace booksfolder {
namespace {
bool ensure(const std::string& folder) {
  if (Storage.exists(folder.c_str()) || Storage.mkdir(folder.c_str())) return true;
  LOG_ERR("BOOKS", "Cannot create %s", folder.c_str());
  return false;
}
}  // namespace

std::string normalize(std::string folder) {
  const size_t first = folder.find_first_not_of(" \t/");
  if (first == std::string::npos) return "";
  folder.erase(folder.find_last_not_of(" \t/") + 1);
  return "/" + folder.substr(first);
}

bool set(const std::string& value) {
  const std::string folder = normalize(value);
  if (folder == SETTINGS.booksFolder) return true;
  if (folder.size() >= sizeof(SETTINGS.booksFolder)) return false;
  // The Library skips hidden and system folders.
  if (!folder.empty() && (!library::isLibraryBookFile(folder + "/a.epub") || !ensure(folder))) return false;
  std::strcpy(SETTINGS.booksFolder, folder.c_str());
  library::markLibraryIndexDirty();
  return SETTINGS.saveToFile();
}

std::string forNewBooks() {
  const std::string folder = SETTINGS.booksFolder[0] ? SETTINGS.booksFolder : "/Books";
  return ensure(folder) ? folder : "";
}

bool buildIndex(library::BuildStats& stats) {
  const bool chosen = SETTINGS.booksFolder[0] && ensure(SETTINGS.booksFolder);
  return library::buildLibraryIndex(chosen ? SETTINGS.booksFolder : "/", stats, SETTINGS.libraryUseMetadata != 0);
}

}  // namespace booksfolder
