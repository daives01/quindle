#pragma once

#include <SecureHttpClient.h>
#include <WolfsslCrypto.h>

#include <atomic>

#include "AdeptAccount.h"
#include "AdeptClient.h"
#include "LibbyClient.h"
#include "Platform.h"

// The Libby app's platform on the reader: SecureNet, the card and wolfSSL.
namespace libby {

class DeviceHttp final : public Http {
 public:
  explicit DeviceHttp(std::function<bool()> cancelled) : cancelled_(std::move(cancelled)) {}
  void close() { session.end(); }
  Reply send(const Request& request) override;
  Status download(const std::string& url, const std::string& path) override;

  // Bytes of the running download; the total is 0 while unknown.
  std::atomic<size_t> received{0};
  std::atomic<size_t> total{0};

 private:
  Reply exchange(const Request& request);

  freeink::SecureHttpClient session;
  std::function<bool()> cancelled_;
};

class DeviceFiles final : public Files {
 public:
  Read read(const std::string& path, size_t maxBytes, std::string& out) override;
  bool write(const std::string& path, const std::string& data) override;
  bool exists(const std::string& path) override;
  bool remove(const std::string& path) override;
  bool replace(const std::string& from, const std::string& to) override;
  std::vector<std::string> list(const std::string& folder, const char* extension) override;
  bool isEpub(const std::string& path) override;
  bool writeKey(const std::string& book, const uint8_t (&key)[16], int64_t expires) override;
  bool readKeyExpiry(const std::string& book, int64_t& expires) override;
};

// Everything an activity or the setup page needs. Use from one task at a time.
struct Device {
  explicit Device(std::function<bool()> cancelled);

  // Sets the clock. Certificates, requests and loans all depend on it.
  Status prepareClock();

  DeviceHttp http;
  DeviceFiles files;
  freeink::content::WolfsslCrypto crypto;
  Platform platform;
  AccountStore store;
  AdeptClient adept;
  LibbyClient libby;
};

// This reader's id for activations: the one that /api/status gives the
// Protected Content plugin. Empty when the reader has no secret.
std::string activationDeviceId();

}  // namespace libby
