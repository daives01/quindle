#include "PersistableStore.h"

#include <BufferedFile.h>
#include <HalStorage.h>
#include <Logging.h>
#include <ObfuscationUtils.h>

#include <algorithm>
#include <cstring>
#include <limits>

bool PersistableStoreBase::setAsideUnread(const char* path) {
  const std::string saved(path);
  const std::string backup = saved + ".bak";
  const std::string& source = Storage.exists(path) ? saved : backup;
  if (!Storage.exists(source.c_str())) return true;
  {
    JsonDocument doc;
    if (readDocFromFile(path, doc)) return false;
  }
  {
    HalFile file = Storage.open(source.c_str());
    if (!file) return false;
    uint8_t buffer[256];
    for (uint64_t left = file.fileSize64(); left > 0;) {
      const int n = file.read(buffer, std::min<uint64_t>(left, sizeof(buffer)));
      if (n <= 0) return false;
      left -= n;
    }
  }
  const std::string bad = saved + ".bad";
  if (Storage.exists(bad.c_str())) Storage.remove(bad.c_str());
  LOG_ERR("PERSIST", "Setting aside unusable %s", source.c_str());
  return Storage.rename(source.c_str(), bad.c_str());
}

bool PersistableStoreBase::writeDocToFile(const char* path, const JsonDocument& doc, const size_t maxBytes) {
  const size_t size = measureJson(doc);
  String json;
  if (doc.overflowed() || size > maxBytes || !json.reserve(size)) {
    LOG_ERR("PERSIST", "Document too large or out of memory writing %s", path);
    return false;
  }
  serializeJson(doc, json);
  // String drops text it cannot allocate; a short result must not replace the file.
  if (json.length() != size) {
    LOG_ERR("PERSIST", "Out of memory writing %s", path);
    return false;
  }
  Storage.mkdir("/.crosspoint");
  if (!Storage.writeFile(path, json)) {
    LOG_ERR("PERSIST", "Failed to write %s", path);
    return false;
  }
  return true;
}

bool PersistableStoreBase::readDocFromFile(const char* path, JsonDocument& doc, const size_t maxBytes) {
  HalFile file;
  if (Storage.exists(path)) {
    file = Storage.open(path);
  } else {
    // A power cut between the two renames in Storage.writeFile can leave just the backup.
    const std::string backup = std::string(path) + ".bak";
    if (!Storage.exists(backup.c_str())) return false;
    file = Storage.open(backup.c_str());
  }
  const uint64_t size = file && !file.isDirectory() ? file.fileSize64() : 0;
  if (size == 0 || size > maxBytes) {
    LOG_ERR("PERSIST", "Cannot open %s or invalid size", path);
    return false;
  }
  serialization::BufferedFileReader input(file, std::min<size_t>(size, 2048));
  auto error = deserializeJson(doc, input);
  if (error) {
    LOG_ERR("PERSIST", "JSON parse error in %s: %s", path, error.c_str());
    return false;
  }
  return true;
}

std::string PersistableStoreBase::extractPassword(JsonVariantConst doc, bool& needsResave) {
  bool valid = false;
  return extractPassword(doc, needsResave, std::numeric_limits<size_t>::max(), valid);
}

std::string PersistableStoreBase::extractPassword(JsonVariantConst doc, bool& needsResave, const size_t maxLength,
                                                  bool& valid) {
  valid = true;
  bool ok = false;
  bool tooLong = false;
  std::string pass = obfuscation::deobfuscateFromBase64(doc["password_obf"] | "", maxLength, &ok, &tooLong);
  if (tooLong) {
    valid = false;
    return "";
  }
  if (!ok) {
    // Deobfuscation failed — fall back to legacy plaintext password.
    const char* legacyPassword = doc["password"] | "";
    const size_t legacyLength = strlen(legacyPassword);
    if (legacyLength > maxLength) {
      valid = false;
      return "";
    }
    pass.assign(legacyPassword, legacyLength);
    if (!pass.empty()) needsResave = true;
  }
  // A successfully decoded empty string is a legitimate value; preserve as-is.
  return pass;
}
