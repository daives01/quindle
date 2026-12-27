#pragma once

#include <string>

#include "AdeptAccount.h"
#include "Codec.h"
#include "Platform.h"
#include "Xml.h"

// Talks to the ADEPT services: activates this reader and fulfils ACSM files.
namespace libby {

// A fulfilled loan: where the encrypted book is and the licence that opens it.
struct Grant {
  std::string url;
  std::string rights;  // contents of the .rights file
  int64_t expires = 0;
  uint8_t key[16] = {};
  ~Grant();
};

class AdeptClient {
 public:
  explicit AdeptClient(Platform& platform, std::string service = ADEPT_SERVICE)
      : platform_(platform), service_(std::move(service)) {}

  // Signs in and activates. `deviceId` is this reader's stable id. Refuses when
  // an activated account exists. After a lost reply it returns Pending until
  // the user asks for `retry`, which sends the saved identity again.
  Status activate(AccountStore& store, const std::string& deviceId, const std::string& user,
                  const std::string& password, bool retry);

  Status fulfill(Account& account, const std::string& acsm, Grant& grant);

  // Derives the key again from a .rights file.
  Status openRights(const Account& account, const std::string& rights, uint8_t (&key)[16], int64_t& expires);

  // Appends a signature over `root`. For tests and requests.
  bool sign(const Account& account, xml::Node& root);

 private:
  using NodePtr = std::unique_ptr<xml::Node>;
  Status post(const std::string& url, const xml::Node& root, NodePtr& reply, bool* rejected = nullptr,
              const std::function<bool()>& beforeSend = nullptr);
  Status get(const std::string& url, NodePtr& reply);
  Status bootstrap(Account& account);
  Status signIn(Account& account, const std::string& user, const std::string& password);
  Status requestActivation(AccountStore& store, Checkpoint& checkpoint);
  Status authorizeOperator(Account& account, const std::string& operatorUrl, bool again);
  Status serviceCertificate(Account& account, const std::string& operatorUrl, const std::string& licenseUrl,
                            std::string& certificate);
  void notify(const Account& account, const xml::Node& reply);
  bool makeIdentity(const std::string& deviceId, Account& account);
  void addNonce(xml::Node& root) const;
  std::string wrap(const std::string& salt, const Bytes& key);
  bool unwrap(const std::string& salt, const std::string& wrapped, Bytes& key);

  Platform& platform_;
  std::string service_;
};

}  // namespace libby
