#pragma once

#include <deque>
#include <map>
#include <set>

#include "OpensslCrypto.h"
#include "Vectors.h"
#include "src/libby/AdeptClient.h"
#include "src/libby/Codec.h"
#include "src/libby/Shelf.h"

namespace libby {

struct FakeFiles : Files {
  std::map<std::string, std::string> files;
  std::map<std::string, int64_t> keys;  // book path to expiry
  std::set<std::string> unwritable;
  std::set<std::string> unreadable;

  Read read(const std::string& path, size_t maxBytes, std::string& out) override {
    if (unreadable.count(path)) return Read::Failed;
    const auto it = files.find(path);
    if (it == files.end()) return Read::Missing;
    if (it->second.size() > maxBytes) return Read::Failed;
    out = it->second;
    return Read::Ok;
  }
  bool write(const std::string& path, const std::string& data) override {
    if (unwritable.count(path)) return false;
    files[path] = data;
    return true;
  }
  bool exists(const std::string& path) override { return files.count(path) != 0; }
  bool remove(const std::string& path) override { return files.erase(path) != 0; }
  bool replace(const std::string& from, const std::string& to) override {
    if (!files.count(from) || unwritable.count(to)) return false;
    files[to] = files[from];
    files.erase(from);
    return true;
  }
  std::vector<std::string> list(const std::string& folder, const char* extension) override {
    std::vector<std::string> paths;
    for (const auto& [path, data] : files) {
      const size_t slash = path.rfind('/'), dot = path.rfind('.');
      if (path.substr(0, slash ? slash : 1) == folder && dot != std::string::npos && path.substr(dot) == extension)
        paths.push_back(path);
    }
    return paths;
  }
  bool isEpub(const std::string& path) override { return files[path].rfind("PK", 0) == 0; }
  bool writeKey(const std::string& book, const uint8_t (&key)[16], int64_t expires) override {
    if (unwritable.count(book + ".key")) return false;
    lastKey = base64(key, sizeof(key));
    keys[book] = expires;
    files[book + ".key"] = "wrapped";
    return true;
  }
  bool readKeyExpiry(const std::string& book, int64_t& expires) override {
    if (!files.count(book + ".key")) return false;
    expires = keys[book];
    return true;
  }
  std::string lastKey;
};

struct FakeHttp : Http {
  struct Route {
    std::string match;  // the URL contains this
    Reply reply;
    bool connects = true;
  };
  std::deque<Route> routes;  // the first match answers; the last one for a URL stays
  std::vector<Request> requests;
  std::function<void(const Request&)> onSend;
  FakeFiles* files = nullptr;
  Status downloadResult;
  std::string downloadBody = "PK\x03\x04 book";
  std::vector<std::string> downloads;

  void on(const std::string& match, int status, const std::string& body) {
    routes.push_back({match, {status, body, true}, true});
  }
  size_t count(const std::string& match) const {
    size_t n = 0;
    for (const Request& request : requests) n += request.url.find(match) != std::string::npos;
    return n;
  }
  Reply send(const Request& request) override {
    for (auto it = routes.begin(); it != routes.end(); ++it) {
      if (request.url.find(it->match) == std::string::npos) continue;
      if (!it->connects) return {};
      if (request.beforeSend && !request.beforeSend()) return {};
      requests.push_back(request);
      if (onSend) onSend(request);
      const Route route = *it;
      for (auto later = it + 1; later != routes.end(); ++later) {
        if (later->match == route.match) {
          routes.erase(it);
          break;
        }
      }
      return route.reply;
    }
    requests.push_back(request);
    return {404, "", true};
  }
  Status download(const std::string& url, const std::string& path) override {
    downloads.push_back(url);
    files->files[path] = downloadBody;
    return downloadResult;
  }
};

struct World {
  FakeFiles files;
  FakeHttp http;
  OpensslCrypto crypto;
  int64_t now = 1798243200000;  // 2026-12-26
  bool cancel = false;
  Platform platform{http, files, crypto, [this] { return now; }, [this] { return cancel; }};

  World() { http.files = &files; }

  static Account activated() {
    Account account;
    account.salt = "AAECAwQFBgcICQoLDA0ODw==";
    account.serial = "serial";
    account.fingerprint = "fingerprint";
    account.describeClient();
    account.username = "reader@example.com";
    account.userUuid = vectors::USER;
    account.deviceUuid = "urn:uuid:device";
    account.signingKey = vectors::SIGNING_KEY;
    account.signingCert = vectors::SIGNING_CERT;
    account.privateLicenseKey = vectors::LICENSE_KEY;
    account.licenseCertificate = "bGljZW5zZQ==";
    account.authenticationCertificate = vectors::SERVICE_CERT;
    return account;
  }
};

}  // namespace libby
