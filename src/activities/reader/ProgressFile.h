#pragma once

#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

namespace ProgressFile {

// replaceFile keeps the previous file as .bak until the new one is committed.
inline bool open(const std::string& cachePath, HalFile& file, const char* name = "/progress.bin") {
  const auto path = cachePath + name;
  const auto backup = path + ".bak";
  return Storage.openFileForRead("PRG", Storage.exists(backup.c_str()) ? backup : path, file);
}

// The first render saves automatically. Keep I/O errors distinct from a missing position.
inline int read(const std::string& cachePath, uint8_t* data, size_t capacity) {
  HalFile file;
  if (!open(cachePath, file)) {
    const auto path = cachePath + "/progress.bin";
    return Storage.exists(path.c_str()) || Storage.exists((path + ".bak").c_str()) ? -1 : 0;
  }
  const auto size = std::min(file.size(), capacity);
  const int count = file.read(data, size);
  return count == static_cast<int>(size) ? count : -1;
}

inline bool writeAtomic(const std::string& cachePath, const uint8_t* data, size_t len,
                        const char* name = "/progress.bin") {
  const std::string finalPath = cachePath + name;
  const std::string tmpPath = finalPath + ".tmp";

  {
    HalFile f;
    if (!Storage.openFileForWrite("PRG", tmpPath, f)) {
      LOG_ERR("PRG", "Could not open temp progress file for write: %s", tmpPath.c_str());
      return false;
    }
    const size_t written = f.write(data, len);
    if (written != len) {
      LOG_ERR("PRG", "Short write saving progress to %s: %u/%u bytes", tmpPath.c_str(), (unsigned)written,
              (unsigned)len);
      return false;
    }
    if (!f.close()) return false;
  }
  return Storage.replaceFile(tmpPath.c_str(), finalPath.c_str());
}

}  // namespace ProgressFile
