#pragma once

#include <Crypto.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

// What the Libby app needs from the reader, so that its logic runs in tests.
namespace libby {

enum class Error {
  None,
  Cancelled,
  Network,       // no connection, a failed certificate check or a lost reply
  Server,        // the service refused; `Status::code` may say why
  Reply,         // the service sent something unexpected
  Clock,         // the time is unknown, so certificates and dates mean nothing
  Card,          // the card could not be read or written
  Reader,        // this reader has no usable device secret
  NotLinked,     // Libby has no library card for this reader
  CodeLapsed,    // nobody entered the Libby code in time
  Outdated,      // Libby no longer accepts this client version
  NoFormat,      // the loan has no format this reader opens
  NotActivated,  // no activated account on this reader
  Pending,       // an activation was sent and its reply was lost
  PendingOther,  // the same, for another account name
  Damaged,       // saved account files that must not be replaced blindly
  WrongAccount,  // the licence belongs to another account
  License,       // the licence has no usable key
  Expired,       // the licence has already ended
  Unwritten,     // activated, but the credential could not be saved
};

struct Status {
  Error error = Error::None;
  // A short code from the service, such as E_ADEPT_LIC_EXPIRED. Never a URL.
  std::string code;

  Status() = default;
  Status(const Error e) : error(e) {}  // NOLINT(google-explicit-constructor)
  Status(const Error e, std::string c) : error(e), code(std::move(c)) {}
  bool ok() const { return error == Error::None; }
};

struct Request {
  const char* method = "GET";
  std::string url;
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;
  size_t maxReply = 64 * 1024;
  bool followRedirects = true;
  bool repeatable = false;  // A stale connection may cause a retry.
  // Runs once the connection is open, just before the request is sent. The
  // request is then sent exactly once, and a cancel no longer interrupts it.
  // Returning false stops before anything is sent.
  std::function<bool()> beforeSend;
};

struct Reply {
  int status = -1;  // below zero: no complete reply
  std::string body;
  bool sent = false;  // the request may have reached the server
  bool ok() const { return status >= 200 && status < 300; }
};

class Http {
 public:
  virtual ~Http() = default;
  virtual Reply send(const Request& request) = 0;
  // Downloads to `path`. True only when the whole body arrived.
  virtual Status download(const std::string& url, const std::string& path) = 0;
};

class Files {
 public:
  enum class Read { Ok, Missing, Failed };
  virtual ~Files() = default;
  virtual Read read(const std::string& path, size_t maxBytes, std::string& out) = 0;
  // Replaces the file in one step, creating its folder.
  virtual bool write(const std::string& path, const std::string& data) = 0;
  virtual bool exists(const std::string& path) = 0;
  virtual bool remove(const std::string& path) = 0;
  virtual bool replace(const std::string& from, const std::string& to) = 0;
  // Full paths of the folder's files with this extension, without hidden ones.
  virtual std::vector<std::string> list(const std::string& folder, const char* extension) = 0;
  virtual bool isEpub(const std::string& path) = 0;
  // The device-wrapped content key next to a book. See lib/Epub/BookKey.h.
  virtual bool writeKey(const std::string& book, const uint8_t (&key)[16], int64_t expires) = 0;
  virtual bool readKeyExpiry(const std::string& book, int64_t& expires) = 0;
};

struct Platform {
  Http& http;
  Files& files;
  freeink::content::Crypto& crypto;
  std::function<int64_t()> nowMs;  // zero when the clock is not set
  std::function<bool()> cancelled;
};

}  // namespace libby
