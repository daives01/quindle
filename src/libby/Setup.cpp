#include "Setup.h"

#include <Logging.h>
#include <Memory.h>

#include "Codec.h"
#include "Shelf.h"
#include "util/BooksFolder.h"
#include "util/StringUtils.h"

namespace libby {

namespace {
const char* errorName(const Error error) {
  switch (error) {
    case Error::None:
      return "";
    case Error::Network:
      return "network";
    case Error::Clock:
      return "clock";
    case Error::Card:
    case Error::Unwritten:
      return "card";
    case Error::Pending:
      return "pending";
    case Error::PendingOther:
      return "other";
    case Error::Damaged:
      return "damaged";
    default:
      return "refused";
  }
}
}  // namespace

Setup::Setup() : device_(makeUniqueNoThrow<Device>([this] { return worker_.cancelled(); })) {}

// Reads the saved account once, and again after each attempt.
void Setup::settle() {
  if (loaded_ || busy() || !device_) return;
  state_ = device_->store.load();
  loaded_ = true;
}

bool Setup::ready() {
  settle();
  return !busy() && state_ == AccountState::Ready;
}

bool Setup::activate(std::string user, std::string password, const bool retry) {
  if (busy() || !device_ || ready()) return false;
  if (deviceId_.empty()) deviceId_ = activationDeviceId();
  loaded_ = false;
  return worker_.start([this, user = std::move(user), password = std::move(password), retry]() mutable {
    result_ = device_->prepareClock();
    if (result_.ok()) result_ = device_->adept.activate(device_->store, deviceId_, user, password, retry);
    wipe(password.data(), password.size());
    if (!result_.ok()) LOG_ERR("LIBBY", "Activation: %d %s", static_cast<int>(result_.error), result_.code.c_str());
  });
}

Status Setup::saveAcsm(const std::string& acsm) {
  const std::string title = Shelf::acsmTitle(acsm);
  if (title.empty()) return Error::Reply;
  const std::string folder = booksfolder::forNewBooks();
  const std::string path = folder + "/" + StringUtils::sanitizeFilename(title, Shelf::MAX_NAME_BYTES) + ".acsm";
  if (!device_ || folder.empty() || !device_->files.write(path, acsm)) return Error::Card;
  acsmPath_ = path;
  return {};
}

void Setup::describe(JsonDocument& out) {
  if (busy()) {
    out["state"] = "busy";
    return;
  }
  settle();
  static constexpr const char* STATES[] = {"missing", "ready", "pending", "damaged"};
  out["state"] = STATES[static_cast<size_t>(state_)];
  if (!device_) return;
  const Checkpoint* checkpoint = device_->store.checkpoint();
  if (state_ == AccountState::Ready) {
    out["account"] = device_->store.account().username;
  } else if (checkpoint) {
    out["account"] = checkpoint->account;
  }
  if (state_ != AccountState::Ready && !result_.ok()) {
    out["error"] = errorName(result_.error);
    if (result_.error != Error::PendingOther) out["code"] = result_.code;
  }
}

}  // namespace libby
