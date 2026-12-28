#pragma once

#include <string>
#include <utility>
#include <vector>

#include "Platform.h"

// The activated account and its files, in the format of the Protected Content
// plugin, so that either can use what the other set up.
namespace libby {

inline constexpr char ADEPT_SERVICE[] = "https://adeactivate.adobe.com/adept";

// Binary values are base64, as in the files.
struct Account {
  std::string salt;
  std::string serial, fingerprint, deviceClass, deviceType, deviceName, hobbes, clientOS, clientLocale;
  std::string acsServer, authUrl, userInfoUrl, activationUrl, certificate, authenticationCertificate;
  std::string username, userUuid, deviceUuid, licenseCertificate, privateLicenseKey, signingKey, signingCert;
  std::vector<std::string> operatorUrls;
  std::vector<std::pair<std::string, std::string>> licenseServiceCerts;  // licence URL, certificate

  // Fills in the client description that older files leave out.
  void describeClient();
  bool hasIdentity() const { return !salt.empty() && !serial.empty() && !fingerprint.empty(); }
  bool hasKeys() const {
    return !userUuid.empty() && !signingKey.empty() && !signingCert.empty() && !privateLicenseKey.empty();
  }
  bool activated() const { return hasIdentity() && hasKeys() && !deviceUuid.empty(); }
};

// Progress of an activation. `requested` is on the card before the request is
// sent: a lost reply must never lead to a second activation by itself.
struct Checkpoint {
  std::string deviceId;
  std::string account;
  bool requested = false;
  Account session;
  std::string lastError;

  bool pending() const { return requested && session.deviceUuid.empty(); }
};

enum class AccountState {
  Missing,  // nothing saved, or a sign-in that never reached activation
  Ready,
  Pending,  // sent, and the reply was lost
  Damaged,
};

class AccountStore {
 public:
  // `pluginDir` is the installed Protected Content plugin's folder, or empty.
  AccountStore(Files& files, const std::string& pluginDir);

  // Finds the account. An activation whose credential was never saved is saved now.
  AccountState load();
  const Account& account() const { return account_; }
  Account& account() { return account_; }
  // The checkpoint, if one exists.
  const Checkpoint* checkpoint() const { return hasCheckpoint_ ? &checkpoint_ : nullptr; }
  // The device identity to reuse: from the checkpoint or an incomplete credential.
  const Account* identity() const;

  bool saveCheckpoint(const Checkpoint& checkpoint);
  bool saveCredential(const Account& account);
  bool saveCaches() const;

  static bool parseCredential(const std::string& text, Account& account);
  static std::string formatCredential(const Account& account);
  static bool parseCheckpoint(const std::string& json, Checkpoint& checkpoint);
  static std::string formatCheckpoint(const Checkpoint& checkpoint);

 private:
  Files::Read readFirst(const std::vector<std::string>& paths, std::string& text, std::string& found);

  Files& files_;
  std::vector<std::string> credentialPaths_;
  std::vector<std::string> checkpointPaths_;
  Account account_;
  Checkpoint checkpoint_;
  bool hasCheckpoint_ = false;
};

}  // namespace libby
