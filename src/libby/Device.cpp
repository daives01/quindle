#include "Device.h"

#include <BookKey.h>
#include <DeviceSecret.h>
#include <FsHelpers.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <Logging.h>
#include <ResumableFetch.h>
#include <TrustedTime.h>
#include <Util.h>

#include <algorithm>

#include "Codec.h"
#include "RootCertificates.h"
#include "network/TransferBuffer.h"
#include "network/WifiPowerSaveGuard.h"
#include "util/PluginLocations.h"

namespace libby {

namespace {

constexpr uint32_t TIMEOUT_MS = 30000;
constexpr uint32_t CLOCK_TIMEOUT_MS = 10000;
constexpr int MAX_REDIRECTS = 5;

void configure(freeink::SecureHttpClient& http) {
  http.setUserAgent("CrossPoint-ESP32-" CROSSPOINT_VERSION);
  http.setCACert(ROOT_CERTIFICATES);
  http.setTimeout(TIMEOUT_MS);
}

// Appends without a throwing allocation: a failed one would restart the reader.
bool append(std::string& body, const uint8_t* data, const size_t size, const size_t limit) {
  if (size > limit - body.size()) return false;
  const size_t needed = body.size() + size;
  if (needed > body.capacity()) {
    const size_t capacity = std::min(limit, std::max(needed, body.capacity() * 2 + 4096));
    if (!freeink::content::heapProbe(capacity + 64)) return false;
    body.reserve(capacity);
  }
  body.append(reinterpret_cast<const char*>(data), size);
  return true;
}

// Only the server's name: addresses carry tokens.
void logRequest(const char* what, const std::string& url, const int status, const unsigned long start) {
  const auto heap = HalMemory::getInternalHeap();
  LOG_INF("LIBBY", "%s %.60s: %d in %lu ms, internal RAM %zu, lowest %zu", what, freeink::fetchOrigin(url).c_str(),
          status, millis() - start, heap.freeBytes, heap.minFreeBytes);
}

std::string testBase(const char* name, const char* production) {
#ifdef SIMULATOR
  if (const char* base = getenv(name)) return base;
#endif
  return production;
}

}  // namespace

Reply DeviceHttp::send(const Request& request) {
  const unsigned long start = millis();
  const Reply reply = exchange(request);
  logRequest(request.method, request.url, reply.status, start);
  return reply;
}

Reply DeviceHttp::exchange(const Request& request) {
  Reply reply;
  const WifiPowerSaveGuard fullPower;
  const freeink::SecureHttpClient::AbortCallback abort = request.beforeSend ? nullptr : cancelled_;
  std::string url = request.url;
  std::string method = request.method;
  const std::string* body = &request.body;
  const std::string empty;
  const bool reuse = request.repeatable && method == "GET" && !request.beforeSend;
  auto& http = session;
  for (int hop = 0;; hop++) {
    if (!reuse) http.end();
    http.setReuse(reuse);
    configure(http);
    // A checkpointed request always starts on a fresh socket.
    if (!http.begin(url) || !http.connect(cancelled_)) {
      LOG_ERR("LIBBY", "No connection");
      return reply;
    }
    // Another server gets no token.
    const bool sameOrigin = freeink::fetchOrigin(url) == freeink::fetchOrigin(request.url);
    for (const auto& [name, value] : request.headers) {
      if (sameOrigin || name == "Accept") http.addHeader(name, value);
    }
    if (request.beforeSend && !request.beforeSend()) return reply;

    reply.sent = true;
    reply.body.clear();
    bool fits = true;
    const auto collect = [&](const uint8_t* data, const size_t size) {
      fits = append(reply.body, data, size, request.maxReply);
      return fits;
    };
    const int status =
        http.sendRequest(method.c_str(), reinterpret_cast<const uint8_t*>(body->data()), body->size(), collect, abort);
    if (status < 0 || !fits || !http.responseComplete()) {
      LOG_ERR("LIBBY", "Incomplete reply: status=%d fits=%d", status, fits);
      return reply;
    }
    const std::string location = http.getHeader("location");
    const bool redirect = status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
    std::string next;
    if (!redirect || !request.followRedirects || hop == MAX_REDIRECTS || location.empty() ||
        !freeink::SecureHttpClient::resolveUrl(url, location, next) ||
        (url.rfind("https://", 0) == 0 && next.rfind("https://", 0) != 0)) {
      reply.status = status;
      return reply;
    }
    url = next;
    if (status <= 303 && method != "GET") {
      method = "GET";
      body = &empty;
    }
  }
}

Status DeviceHttp::download(const std::string& url, const std::string& path) {
  close();
  received = total = 0;
  const unsigned long start = millis();
  const std::string folder = path.substr(0, path.rfind('/'));
  if (!folder.empty() && !Storage.ensureDirectoryExists(folder.c_str())) return Error::Card;

  const WifiPowerSaveGuard fullPower;
  HalFile file;
  if (!Storage.openFileForWrite("LIBBY", path, file)) return Error::Card;
  TransferBuffer buffer;
  freeink::FetchSink sink;
  sink.write = [&](const uint8_t* data, const size_t size) { return buffer.write(file, data, size); };
  sink.rewind = [&] {
    buffer = {};
    if (!file.close()) return false;
    return Storage.openFileForWrite("LIBBY", path, file);
  };
  sink.progress = [this](const size_t bytes, const size_t size) {
    received = bytes;
    total = size;
  };
  const freeink::FetchResult result = freeink::fetchResumable(
      url, {}, [](freeink::SecureHttpClient& http, bool) { configure(http); }, sink, cancelled_);
  logRequest("Book", url, result.status, start);
  LOG_INF("LIBBY", "Book: %zu of %zu bytes", result.bytes, result.total);
  if (!buffer.close(file)) return Error::Card;
  if (result.aborted || cancelled_()) return Error::Cancelled;
  if (result.stopped) return Error::Card;
  if (result.status >= 300) return {Error::Server, "HTTP " + std::to_string(result.status)};
  return result.complete ? Status() : Status(Error::Network);
}

Files::Read DeviceFiles::read(const std::string& path, const size_t maxBytes, std::string& out) {
  out.clear();
  if (!exists(path)) return Read::Missing;
  size_t size = 0;
  {
    HalFile file;
    if (!Storage.openFileForRead("LIBBY", path, file)) return Read::Failed;
    size = file.fileSize64();
  }
  if (size == 0) return Read::Ok;
  if (size > maxBytes || !Storage.readFileToString("LIBBY", path, maxBytes, out) || out.size() != size) {
    return Read::Failed;
  }
  return Read::Ok;
}

bool DeviceFiles::write(const std::string& path, const std::string& data) {
  const std::string folder = path.substr(0, path.rfind('/'));
  if (!folder.empty() && !Storage.ensureDirectoryExists(folder.c_str())) return false;
  const std::string staged = path + ".tmp";
  bool complete = false;
  {
    HalFile file;
    if (!Storage.openFileForWrite("LIBBY", staged, file)) return false;
    complete = file.write(reinterpret_cast<const uint8_t*>(data.data()), data.size()) == data.size();
    complete = file.close() && complete;
  }
  if (complete && Storage.replaceFile(staged.c_str(), path.c_str())) return true;
  Storage.remove(staged.c_str());
  return false;
}

bool DeviceFiles::exists(const std::string& path) {
  if (Storage.exists(path.c_str())) return true;
  // Power was lost inside replaceFile(): the previous file is still there.
  const std::string backup = path + ".bak";
  return Storage.exists(backup.c_str()) && Storage.rename(backup.c_str(), path.c_str());
}

bool DeviceFiles::remove(const std::string& path) {
  return !Storage.exists(path.c_str()) || Storage.remove(path.c_str());
}

bool DeviceFiles::replace(const std::string& from, const std::string& to) {
  return Storage.replaceFile(from.c_str(), to.c_str());
}

std::vector<std::string> DeviceFiles::list(const std::string& folder, const char* extension) {
  std::vector<std::string> paths;
  HalFile dir = Storage.open(folder.c_str());
  if (!dir || !dir.isDirectory()) return paths;
  char name[256];
  for (HalFile entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    if (entry.isDirectory() || entry.getName(name, sizeof(name)) == 0 || name[0] == '.') continue;
    if (!FsHelpers::checkFileExtension(std::string_view(name), extension)) continue;
    paths.push_back((folder == "/" ? "" : folder) + "/" + name);
  }
  return paths;
}

// Local file header at the start, end record near the end.
bool DeviceFiles::isEpub(const std::string& path) {
  HalFile file;
  if (!Storage.openFileForRead("LIBBY", path, file)) return false;
  const size_t size = file.fileSize64();
  uint8_t magic[4];
  if (size < 22 || file.read(magic, sizeof(magic)) != sizeof(magic) || memcmp(magic, "PK\3\4", 4) != 0) return false;
  constexpr size_t MAX_TAIL = 4096;
  const size_t tail = std::min(size, MAX_TAIL);
  std::string end;
  if (!freeink::content::heapProbe(tail + 64)) return false;
  end.resize(tail);
  if (!file.seek64(size - tail) || file.read(end.data(), tail) != static_cast<int>(tail)) return false;
  return end.find("PK\5\6") != std::string::npos;
}

bool DeviceFiles::writeKey(const std::string& book, const uint8_t (&key)[16], const int64_t expires) {
  return bookkey::write(book, key, sizeof(key), expires);
}

bool DeviceFiles::readKeyExpiry(const std::string& book, int64_t& expires) {
  if (!Storage.exists((book + ".key").c_str())) return false;
  uint8_t key[bookkey::MAX_KEY_LEN];
  const size_t size = bookkey::read(book, key, &expires);
  wipe(key, sizeof(key));
  return size != 0;
}

Device::Device(std::function<bool()> cancelled)
    : http(cancelled),
      platform{http, files, crypto, [] { return trustedtime::trustedNow() * 1000; }, cancelled},
      store(files, PluginLocations::findPluginDirOnDisk("protected-content")),
      adept(platform, testBase("LIBBY_TEST_ADEPT", ADEPT_SERVICE)),
      libby(platform, testBase("LIBBY_TEST_BASE", "https://sentry.libbyapp.com")) {}

Status Device::prepareClock() {
  trustedtime::startSync();
  const unsigned long start = millis();
  while (!trustedtime::trustedNow()) {
    if (platform.cancelled()) return Error::Cancelled;
    if (millis() - start >= CLOCK_TIMEOUT_MS) return Error::Clock;
    delay(100);
  }
  return {};
}

std::string activationDeviceId() {
  uint8_t input[32 + 17];
  uint8_t secret[32];
  if (!deviceSecret(secret)) return {};
  static constexpr char PLUGIN[] = "protected-content";
  static_assert(sizeof(PLUGIN) - 1 == sizeof(input) - sizeof(secret));
  memcpy(input, secret, sizeof(secret));
  memcpy(input + sizeof(secret), PLUGIN, sizeof(PLUGIN) - 1);
  freeink::content::WolfsslCrypto crypto;
  uint8_t digest[32];
  crypto.sha256(input, sizeof(input), digest);
  wipe(secret, sizeof(secret));
  wipe(input, sizeof(input));
  return hex(digest, sizeof(digest));
}

}  // namespace libby
