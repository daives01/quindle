#include "BooksFolder.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <Logging.h>

#include <cstring>

#include "CrossPointSettings.h"
#include "components/UITheme.h"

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

bool buildIndex(GfxRenderer& renderer, library::BuildStats& stats) {
  if (SETTINGS.booksFolder[0] && !ensure(SETTINGS.booksFolder)) return false;
  constexpr unsigned long COUNT_INTERVAL_MS = 2000;  // each count is a screen refresh
  GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
  unsigned long shownAt = millis();
  const auto showCount = [&](const uint16_t books) {
    if (millis() - shownAt < COUNT_INTERVAL_MS) return;
    char text[64];
    snprintf(text, sizeof(text), "%s %u", tr(STR_LIBRARY_REBUILDING), static_cast<unsigned>(books));
    GUI.drawPopup(renderer, text);
    shownAt = millis();
  };
  return library::buildLibraryIndex(SETTINGS.booksFolder[0] ? SETTINGS.booksFolder : "/", stats,
                                    SETTINGS.libraryUseMetadata != 0, showCount);
}

}  // namespace booksfolder
