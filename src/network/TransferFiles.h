#pragma once

#include <HalStorage.h>
#include <strings.h>

#include "util/BookCacheUtils.h"

namespace transfer {

inline bool publishUpload(HalFile& file, const char* stage, const char* destination) {
  if (file.close() && !Storage.exists(destination) && Storage.rename(stage, destination)) return true;
  Storage.remove(stage);
  return false;
}

// replaceFile() uses this name. A .davtmp left by an interrupted upload is overwritten.
inline bool canStage(const std::string& destination) { return !Storage.exists((destination + ".bak").c_str()); }

inline bool canStageUpload(const std::string& destination) {
  return canStage(destination) && !Storage.exists((destination + ".part").c_str());
}

// FAT needs an intermediate name even when only the case changes.
inline bool moveOver(const std::string& source, const std::string& destination) {
  const bool rename = strcasecmp(source.c_str(), destination.c_str()) == 0;
  const auto& old = rename ? source : destination;
  auto file = Storage.open(old.c_str());
  if (!file || (!rename && file.isDirectory())) return false;
  file.close();

  std::string stage = old;
  stage.insert(stage.rfind('/') + 1, "dav-old-");
  for (const char* suffix : {"", ".key", ".rights", ".meta.json"}) {
    if (Storage.exists((stage + suffix).c_str())) return false;
  }
  if (!moveBookFile(old, stage)) return false;
  if (!moveBookFile(rename ? stage : source, destination)) {
    moveBookFile(stage, old);
    return false;
  }
  if (!rename) removeBookFile(stage);
  return true;
}

}  // namespace transfer
