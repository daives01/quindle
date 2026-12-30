#pragma once

#include <ArduinoJson.h>

#include <memory>
#include <string>

#include "Device.h"
#include "util/BackgroundTask.h"

// Activates the book account and takes ACSM files for the /libby page. Activation takes a while, so
// it runs in the background and the page asks how it went.
namespace libby {

class Setup {
 public:
  Setup();
  bool ready();
  bool busy() const { return worker_.running(); }
  // Starts signing in. False when busy, already set up or out of memory.
  bool activate(std::string user, std::string password, bool retry);
  // Saves an ACSM file with the books, for the Libby app to download.
  Status saveAcsm(const std::string& acsm);
  // Where the last file was saved, or empty.
  const std::string& acsmPath() const { return acsmPath_; }
  // {"state":"ready|missing|pending|damaged|busy","account":…,"error":…,"code":…}
  void describe(JsonDocument& out);

 private:
  void settle();

  BackgroundTask worker_;
  std::unique_ptr<Device> device_;
  AccountState state_ = AccountState::Missing;
  std::string deviceId_;
  Status result_;
  std::string acsmPath_;
  bool loaded_ = false;
};

}  // namespace libby
