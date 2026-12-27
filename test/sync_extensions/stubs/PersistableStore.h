#pragma once
#include <ArduinoJson.h>
#include <HalStorage.h>

#include <string>

struct PersistableStoreBase {
  static bool writeDocToFile(const char* path, const JsonDocument& doc, size_t maxBytes = 50000) {
    if (doc.overflowed() || measureJson(doc) > maxBytes || path == fake::failWritePath) return false;
    std::string json;
    serializeJson(doc, json);
    fake::add(path, json);
    return true;
  }
  static bool readDocFromFile(const char* path, JsonDocument& doc, size_t maxBytes = 50000) {
    auto found = fake::files.find(path);
    if (found == fake::files.end()) found = fake::files.find(std::string(path) + ".bak");
    if (found == fake::files.end() || found->second->bytes.size() > maxBytes) return false;
    return !deserializeJson(doc, std::string(found->second->bytes.begin(), found->second->bytes.end()));
  }
};
