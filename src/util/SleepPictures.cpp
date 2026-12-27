#include "SleepPictures.h"

#include <FsHelpers.h>
#include <HalStorage.h>

#include <algorithm>
#include <cstring>

#include "CrossPointSettings.h"

namespace sleep_pictures {
std::vector<std::string> list() {
  std::vector<std::string> paths;
  if (Storage.exists("/sleep.bmp")) paths.emplace_back("/sleep.bmp");
  for (const char* folder : {"/.sleep", "/sleep"}) {
    auto dir = Storage.open(folder);
    if (!dir || !dir.isDirectory()) continue;
    // Longer paths do not fit the setting.
    char name[sizeof(CrossPointSettings::sleepPicture)];
    for (auto file = dir.openNextFile(); file && paths.size() < MAX_LISTED; file = dir.openNextFile()) {
      name[0] = '\0';
      file.getName(name, sizeof(name));
      if (file.isDirectory() || name[0] == '.' || !FsHelpers::hasBmpExtension(name)) continue;
      std::string path = std::string(folder) + "/" + name;
      if (path.size() < sizeof(CrossPointSettings::sleepPicture)) paths.push_back(std::move(path));
    }
  }
  std::sort(paths.begin(), paths.end(), [](const std::string& a, const std::string& b) {
    const int order = strcasecmp(a.c_str() + a.rfind('/'), b.c_str() + b.rfind('/'));
    return order ? order < 0 : a < b;
  });
  return paths;
}

std::string label(const std::string& path) {
  const size_t start = path.rfind('/') + 1;
  std::string name = path.substr(start, path.rfind('.') - start);
  std::replace(name.begin(), name.end(), '_', ' ');
  return name;
}

void choose(const std::string& path) {
  if (path.size() >= sizeof(SETTINGS.sleepPicture)) return;
  strcpy(SETTINGS.sleepPicture, path.c_str());
}
}  // namespace sleep_pictures
