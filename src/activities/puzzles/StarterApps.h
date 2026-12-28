#pragma once

#include <HalMemory.h>
#include <HalStorage.h>
#include <InflateStream.h>
#include <mbedtls/sha256.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "StarterApps.generated.h"

namespace starter {
constexpr size_t CHUNK = 4096;

enum class Match { Unknown, Previous, Current };

inline Match identify(const StarterApp& app, const char* path, uint8_t* buffer, bool includeCurrent = true) {
  auto file = Storage.open(path);
  if (!file || file.isDirectory()) return Match::Unknown;
  char name[64]{};
  if (!file.getName(name, sizeof(name)) || strcmp(name, strrchr(path, '/') + 1)) return Match::Unknown;
  const size_t size = file.size();
  const auto* end = app.versions + app.count;
  const auto* first = app.versions + !includeCurrent;
  if (std::none_of(first, end, [size](const Version& v) { return size == v.size; })) return Match::Unknown;

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  bool ok = mbedtls_sha256_starts(&sha, 0) == 0;
  for (size_t left = size; ok && left;) {
    const size_t n = std::min(left, CHUNK);
    ok = file.read(buffer, n) == static_cast<int>(n) && mbedtls_sha256_update(&sha, buffer, n) == 0;
    left -= n;
  }
  uint8_t hash[32];
  ok = ok && mbedtls_sha256_finish(&sha, hash) == 0;
  mbedtls_sha256_free(&sha);
  if (!file.close() || !ok) return Match::Unknown;
  for (auto v = app.versions; v != end; ++v) {
    if (size == v->size && !memcmp(hash, v->hash, sizeof(hash)))
      return v == app.versions ? Match::Current : Match::Previous;
  }
  return Match::Unknown;
}

inline bool unpack(const StarterApp& app, const char* path, uint8_t* buffer) {
  InflateStream stream;
  if (!stream.init(true)) return false;
  stream.setSource(app.data, app.compressed);
  stream.setZlibWrapped();
  HalFile out;
  if (!Storage.openFileForWrite("Apps", path, out)) return false;
  size_t left = app.versions->size;
  while (left) {
    const size_t n = std::min(left, CHUNK);
    if (!stream.read(buffer, n) || out.write(buffer, n) != n) break;
    left -= n;
  }
  if (out.close() && !left && identify(app, path, buffer) == Match::Current) return true;
  Storage.remove(path);
  return false;
}

inline void update(const StarterApp& app, uint8_t* buffer) {
  const std::string path = std::string("/Apps/") + app.file;
  const std::string tmp = path + ".quindle-new", old = path + ".quindle-old";
  if (Storage.exists(old.c_str())) {
    // Between renames both the staged file and the old copy must be stock.
    if (identify(app, old.c_str(), buffer) != Match::Previous) return;
    if (!Storage.exists(path.c_str())) {
      if (identify(app, tmp.c_str(), buffer) == Match::Unknown || !Storage.rename(old.c_str(), path.c_str())) return;
    } else if (identify(app, path.c_str(), buffer) == Match::Current) {
      Storage.remove(old.c_str());
      return;
    } else
      return;
  }
  if (identify(app, path.c_str(), buffer, false) != Match::Previous || !unpack(app, tmp.c_str(), buffer)) return;
  if (!Storage.rename(path.c_str(), old.c_str())) return;
  if (Storage.rename(tmp.c_str(), path.c_str()))
    Storage.remove(old.c_str());
  else
    Storage.rename(old.c_str(), path.c_str());
}

inline void install(bool updates) {
  const bool existing = Storage.exists("/Apps");
  if (existing && !updates) return;
  auto buffer = HalMemory::allocatePsram(CHUNK);
  if (!buffer) return;
  if (existing) {
    for (const auto& app : STARTER_APPS) update(app, buffer.get());
    return;
  }
  // Publish the whole directory together so an interrupted first install can retry.
  constexpr char stage[] = "/.quindle-apps";
  if (!Storage.ensureDirectoryExists(stage)) return;
  for (const auto& app : STARTER_APPS) {
    const std::string path = std::string(stage) + "/" + app.file;
    if (!unpack(app, path.c_str(), buffer.get())) return;
  }
  Storage.rename(stage, "/Apps");
}
}  // namespace starter
