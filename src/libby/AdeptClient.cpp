#include "AdeptClient.h"

#include <algorithm>
#include <cstring>

#include "License.h"

namespace libby {

namespace {

constexpr char CONTENT_TYPE[] = "application/vnd.adobe.adept+xml";
constexpr int REQUEST_LIFETIME_S = 10 * 60;

xml::Node message(const char* name) {
  xml::Node root{std::string(name)};
  root.attribute("xmlns:adept", ADEPT_NS);
  return root;
}

bool required(const xml::Node* node, std::string& out) {
  if (node) out = node->content();
  return node && !out.empty();
}

// "E_ADEPT_LIC_EXPIRED http://… detail": keep the code, drop addresses and ids.
std::string errorCode(const xml::Node& error) {
  const std::string* data = error.findAttribute("data");
  if (!data) return {};
  std::string code = data->substr(0, data->find_first_of(" \t\r\n"));
  const bool plain = code.size() <= 60 && std::all_of(code.begin(), code.end(),
                                                      [](const unsigned char c) { return isalnum(c) || c == '_'; });
  return plain ? code : std::string();
}

// The service may still name itself with http. Passwords go over https only.
bool secureUrl(std::string& url, const std::string& service) {
  if (service.rfind("https://", 0) != 0) return true;  // a test server
  if (url.rfind("http://", 0) == 0) url.replace(0, 4, "https");
  return url.rfind("https://", 0) == 0;
}

void describeDevice(const Account& account, xml::Node& target) {
  target.add("adept:softwareVersion", account.hobbes);
  target.add("adept:clientOS", account.clientOS);
  target.add("adept:clientLocale", account.clientLocale);
  target.add("adept:clientVersion", account.deviceClass);
  target.add("adept:deviceType", account.deviceType);
  target.add("adept:fingerprint", account.fingerprint);
}

std::string fold(std::string name) {
  const size_t first = name.find_first_not_of(" \t");
  if (first == std::string::npos) return {};
  name = name.substr(first, name.find_last_not_of(" \t") - first + 1);
  std::transform(name.begin(), name.end(), name.begin(), [](const unsigned char c) { return tolower(c); });
  return name;
}

}  // namespace

Grant::~Grant() { wipe(key, sizeof(key)); }

Status AdeptClient::post(const std::string& url, const xml::Node& root, NodePtr& reply, bool* rejected,
                         const std::function<bool()>& beforeSend) {
  if (rejected) *rejected = false;
  Request request;
  request.method = "POST";
  request.url = url;
  request.headers = {{"Content-Type", CONTENT_TYPE}};
  request.body = xml::serialize(root);
  request.maxReply = xml::MAX_BYTES;
  request.followRedirects = !beforeSend;
  request.beforeSend = beforeSend;
  const Reply answer = platform_.http.send(request);
  if (answer.status < 0) return platform_.cancelled() && !answer.sent ? Error::Cancelled : Error::Network;
  reply = xml::parse(answer.body);
  if (reply && xml::isNamed(*reply, "error")) {
    if (rejected) *rejected = true;
    return {Error::Server, errorCode(*reply)};
  }
  if (!answer.ok()) return {Error::Server, "HTTP " + std::to_string(answer.status)};
  return reply ? Status() : Status(Error::Reply);
}

Status AdeptClient::get(const std::string& url, NodePtr& reply) {
  Request request;
  request.url = url;
  const Reply answer = platform_.http.send(request);
  if (platform_.cancelled()) return Error::Cancelled;
  if (answer.status < 0) return Error::Network;
  if (!answer.ok()) return {Error::Server, "HTTP " + std::to_string(answer.status)};
  reply = xml::parse(answer.body);
  if (!reply) return Error::Reply;
  if (xml::isNamed(*reply, "error")) return {Error::Server, errorCode(*reply)};
  return {};
}

bool AdeptClient::sign(const Account& account, xml::Node& root) {
  std::string canonical;
  if (!xml::canonicalize(root, canonical)) return false;
  uint8_t hash[20];
  platform_.crypto.sha1(reinterpret_cast<const uint8_t*>(canonical.data()), canonical.size(), hash);
  Bytes key = unbase64(account.signingKey);
  uint8_t signature[128];
  const bool signedOk = platform_.crypto.rsaPrivateSignRaw(key.data(), key.size(), hash, signature);
  wipe(key.data(), key.size());
  if (signedOk) root.add("adept:signature", base64(signature, sizeof(signature)));
  return signedOk;
}

void AdeptClient::addNonce(xml::Node& root) const {
  const uint64_t now = static_cast<uint64_t>(platform_.nowMs());
  const uint32_t words[] = {0x6f046000u + static_cast<uint32_t>(now), 0x388au + static_cast<uint32_t>(now >> 32), 0};
  uint8_t nonce[12];
  for (size_t i = 0; i < sizeof(nonce); i++) nonce[i] = static_cast<uint8_t>(words[i / 4] >> (8 * (i % 4)));
  root.add("adept:nonce", base64(nonce, sizeof(nonce)));
  root.add("adept:expiration", formatTime(static_cast<int64_t>(now / 1000) + REQUEST_LIFETIME_S));
}

// Private keys travel as IV followed by AES-128-CBC under the device salt.
std::string AdeptClient::wrap(const std::string& salt, const Bytes& key) {
  const Bytes aesKey = unbase64(salt);
  if (aesKey.size() != 16) return {};
  Bytes out(16 + (key.size() / 16 + 1) * 16);
  platform_.crypto.randomBytes(out.data(), 16);
  if (!platform_.crypto.aes128CbcEncrypt(aesKey.data(), out.data(), key.data(), key.size(), out.data() + 16)) return {};
  return base64(out);
}

bool AdeptClient::unwrap(const std::string& salt, const std::string& wrapped, Bytes& key) {
  const Bytes aesKey = unbase64(salt);
  Bytes data = unbase64(wrapped);
  if (aesKey.size() != 16 || data.size() < 32 || data.size() % 16 != 0) return false;
  key.resize(data.size() - 16);
  if (!platform_.crypto.aes128CbcDecrypt(aesKey.data(), data.data(), data.data() + 16, key.size(), key.data())) {
    return false;
  }
  const uint8_t padding = key.back();
  if (padding < 1 || padding > 16) return false;
  key.resize(key.size() - padding);
  return !key.empty();
}

// The serial comes from the reader's own id, so a lost checkpoint does not
// create a second device.
bool AdeptClient::makeIdentity(const std::string& deviceId, Account& account) {
  uint8_t salt[16];
  platform_.crypto.randomBytes(salt, sizeof(salt));
  uint8_t digest[20];
  const std::string seed = "protected-content:v2:" + deviceId;
  platform_.crypto.sha1(reinterpret_cast<const uint8_t*>(seed.data()), seed.size(), digest);
  account.salt = base64(salt, sizeof(salt));
  account.serial = hex(digest, sizeof(digest));
  std::string input = account.serial;
  input.append(reinterpret_cast<const char*>(salt), sizeof(salt));
  platform_.crypto.sha1(reinterpret_cast<const uint8_t*>(input.data()), input.size(), digest);
  account.fingerprint = base64(digest, sizeof(digest));
  account.describeClient();
  account.acsServer = service_;
  account.activationUrl = service_;
  return account.hasIdentity();
}

Status AdeptClient::bootstrap(Account& account) {
  NodePtr info;
  if (const Status status = get(service_ + "/ActivationServiceInfo", info); !status.ok()) return status;
  if (!required(xml::find(*info, "authURL"), account.authUrl) ||
      !required(xml::find(*info, "userInfoURL"), account.userInfoUrl) ||
      !required(xml::find(*info, "certificate"), account.certificate) || !secureUrl(account.authUrl, service_)) {
    return Error::Reply;
  }
  if (const Status status = get(account.authUrl + "/AuthenticationServiceInfo", info); !status.ok()) return status;
  if (!required(xml::find(*info, "certificate"), account.authenticationCertificate)) return Error::Reply;
  account.acsServer = service_;
  account.activationUrl = service_;
  return {};
}

Status AdeptClient::signIn(Account& account, const std::string& user, const std::string& password) {
  Bytes secret = unbase64(account.salt);
  secret.reserve(secret.size() + user.size() + password.size() + 2);
  for (const std::string* part : {&user, &password}) {
    secret.push_back(static_cast<uint8_t>(part->size()));
    secret.insert(secret.end(), part->begin(), part->end());
  }
  const Bytes certificate = unbase64(account.authenticationCertificate);
  uint8_t sealed[512];
  size_t sealedSize = 0;
  const bool encrypted = platform_.crypto.rsaPublicEncrypt(certificate.data(), certificate.size(), secret.data(),
                                                           secret.size(), sealed, sizeof(sealed), &sealedSize);
  wipe(secret.data(), secret.size());
  if (!encrypted) return Error::Reply;

  xml::Node root = message("adept:signIn");
  root.attribute("method", "AdobeID");
  root.add("adept:signInData", base64(sealed, sealedSize));
  static constexpr const char* KEYS[][2] = {{"adept:publicAuthKey", "adept:encryptedPrivateAuthKey"},
                                            {"adept:publicLicenseKey", "adept:encryptedPrivateLicenseKey"}};
  for (const auto& names : KEYS) {
    if (platform_.cancelled()) return Error::Cancelled;
    freeink::content::RsaKeyPairDer pair;
    if (!platform_.crypto.rsaGenerate(&pair)) return Error::Reader;
    root.add(names[0], base64(pair.spki));
    root.add(names[1], wrap(account.salt, pair.pkcs8));
    wipe(pair.pkcs8.data(), pair.pkcs8.size());
  }

  NodePtr credentials;
  if (const Status status = post(account.authUrl + "/SignInDirect", root, credentials); !status.ok()) return status;
  std::string bundle, wrappedKey;
  if (!xml::isNamed(*credentials, "credentials") || !required(xml::find(*credentials, "user"), account.userUuid) ||
      !required(xml::find(*credentials, "pkcs12"), bundle) ||
      !required(xml::find(*credentials, "licenseCertificate"), account.licenseCertificate) ||
      !required(xml::find(*credentials, "encryptedPrivateLicenseKey"), wrappedKey)) {
    return Error::Reply;
  }
  Bytes key, certificateDer;
  if (!unwrap(account.salt, wrappedKey, key)) return Error::Reply;
  account.privateLicenseKey = base64(key);
  wipe(key.data(), key.size());
  const Bytes p12 = unbase64(bundle);
  if (!platform_.crypto.pkcs12Extract(p12.data(), p12.size(), account.salt, &key, &certificateDer)) return Error::Reply;
  account.signingKey = base64(key);
  account.signingCert = base64(certificateDer);
  wipe(key.data(), key.size());
  account.username = user;
  return account.hasKeys() ? Status() : Status(Error::Reply);
}

Status AdeptClient::requestActivation(AccountStore& store, Checkpoint& checkpoint) {
  Account& account = checkpoint.session;
  xml::Node root = message("adept:activate");
  root.attribute("requestType", "initial");
  root.add("adept:fingerprint", account.fingerprint);
  root.add("adept:deviceType", account.deviceType);
  root.add("adept:clientOS", account.clientOS);
  root.add("adept:clientLocale", account.clientLocale);
  root.add("adept:clientVersion", account.deviceClass);
  describeDevice(account, root.children.emplace_back(std::string("adept:targetDevice")));
  addNonce(root);
  root.add("adept:user", account.userUuid);
  if (!sign(account, root)) return Error::Reader;

  const bool wasRequested = checkpoint.requested;
  bool stored = true;
  bool rejected = false;
  NodePtr token;
  Status status = post(account.activationUrl + "/Activate", root, token, &rejected, [&] {
    checkpoint.requested = true;
    stored = store.saveCheckpoint(checkpoint);
    return stored;
  });
  if (!stored) {
    // Nothing was sent. The card may still hold either phase; both are safe.
    checkpoint.requested = wasRequested;
    return Error::Card;
  }
  if (!checkpoint.requested) return status;  // never connected
  if (status.ok() && !required(xml::find(*token, "device"), account.deviceUuid)) status = Error::Reply;
  if (!status.ok()) {
    // Only an explicit refusal proves that no activation was used.
    if (rejected) checkpoint.requested = false;
    checkpoint.lastError = status.code.empty() ? "no reply" : status.code;
    store.saveCheckpoint(checkpoint);
    return rejected ? status : Status(Error::Pending, status.code);
  }
  checkpoint.lastError.clear();
  // Save the device id first: the credential can be rebuilt from it.
  const bool saved = store.saveCheckpoint(checkpoint);
  return store.saveCredential(account) || saved ? Status() : Status(Error::Unwritten);
}

Status AdeptClient::activate(AccountStore& store, const std::string& deviceId, const std::string& user,
                             const std::string& password, const bool retry) {
  if (user.empty() || user.size() > 255 || password.size() > 255) return Error::Server;
  if (deviceId.empty()) return Error::Reader;
  const AccountState state = store.load();
  if (state == AccountState::Ready) return {};
  if (state == AccountState::Damaged) return Error::Damaged;
  if (platform_.nowMs() <= 0) return Error::Clock;

  Checkpoint checkpoint;
  if (const Checkpoint* saved = store.checkpoint()) {
    if (saved->deviceId != deviceId) return Error::Damaged;
    const bool sameUser = fold(saved->account) == fold(user);
    if (saved->pending()) {
      if (!sameUser) return {Error::PendingOther, saved->account};
      if (!retry) return {Error::Pending, saved->lastError};
      checkpoint = *saved;
      return requestActivation(store, checkpoint);
    }
  }

  checkpoint.deviceId = deviceId;
  checkpoint.account = user;
  if (const Account* known = store.identity()) {
    if (!known->hasIdentity()) return Error::Damaged;
    Account& session = checkpoint.session;
    session.salt = known->salt;
    session.serial = known->serial;
    session.fingerprint = known->fingerprint;
    session.deviceClass = known->deviceClass;
    session.deviceType = known->deviceType;
    session.deviceName = known->deviceName;
    session.hobbes = known->hobbes;
    session.clientOS = known->clientOS;
    session.clientLocale = known->clientLocale;
    session.describeClient();
  } else if (!makeIdentity(deviceId, checkpoint.session)) {
    return Error::Reader;
  }
  if (!store.saveCheckpoint(checkpoint)) return Error::Card;
  if (const Status status = bootstrap(checkpoint.session); !status.ok()) return status;
  if (const Status status = signIn(checkpoint.session, user, password); !status.ok()) return status;
  if (platform_.cancelled()) return Error::Cancelled;
  return requestActivation(store, checkpoint);
}

Status AdeptClient::authorizeOperator(Account& account, const std::string& operatorUrl, const bool again) {
  const std::string known = operatorUrl + "/Fulfill";
  auto& urls = account.operatorUrls;
  const bool listed = std::find(urls.begin(), urls.end(), known) != urls.end();
  if (listed && !again) return {};

  xml::Node credentials = message("adept:credentials");
  credentials.add("adept:user", account.userUuid);
  credentials.add("adept:certificate", account.signingCert);
  credentials.add("adept:licenseCertificate", account.licenseCertificate);
  credentials.add("adept:authenticationCertificate", account.authenticationCertificate);
  NodePtr reply;
  if (const Status status = post(operatorUrl + "/Auth", credentials, reply); !status.ok()) return status;

  xml::Node request = message("adept:licenseServiceRequest");
  request.attribute("identity", "user");
  request.add("adept:operatorURL", operatorUrl);
  addNonce(request);
  request.add("adept:user", account.userUuid);
  if (!sign(account, request)) return Error::NotActivated;
  if (const Status status = post(account.activationUrl + "/InitLicenseService", request, reply); !status.ok()) {
    return status;
  }
  if (!listed) urls.push_back(known);
  return {};
}

Status AdeptClient::serviceCertificate(Account& account, const std::string& operatorUrl, const std::string& licenseUrl,
                                       std::string& certificate) {
  for (const auto& [url, saved] : account.licenseServiceCerts) {
    if (url == licenseUrl && !saved.empty()) {
      certificate = saved;
      return {};
    }
  }
  NodePtr reply;
  const Status status = get(operatorUrl + "/LicenseServiceInfo?licenseURL=" + percentEncode(licenseUrl), reply);
  if (!status.ok()) return status;
  if (!required(xml::find(*reply, "certificate"), certificate)) return Error::Reply;
  account.licenseServiceCerts.emplace_back(licenseUrl, certificate);
  return {};
}

// Tells the distributor that the loan arrived. The book opens without it.
void AdeptClient::notify(const Account& account, const xml::Node& reply) {
  const xml::Node* request = xml::find(reply, "notify");
  if (!request) return;
  std::string url;
  const xml::Node* body = xml::child(*request, "body");
  if (!required(xml::child(*request, "notifyURL"), url) || !body) return;
  xml::Node root = message("adept:notification");
  root.add("adept:user", account.userUuid);
  root.add("adept:device", account.deviceUuid);
  xml::Node& copy = root.children.emplace_back(*body);
  if (!copy.findAttribute("xmlns")) copy.attribute("xmlns", ADEPT_NS);
  addNonce(root);
  NodePtr ignored;
  if (sign(account, root)) post(url, root, ignored);
}

Status AdeptClient::fulfill(Account& account, const std::string& acsm, Grant& grant) {
  const NodePtr token = xml::parse(acsm);
  if (!token || !xml::isNamed(*token, "fulfillmentToken")) return Error::Reply;
  std::string operatorUrl;
  if (!required(xml::find(*token, "operatorURL"), operatorUrl)) return Error::Reply;
  while (!operatorUrl.empty() && operatorUrl.back() == '/') operatorUrl.pop_back();

  xml::Node request = message("adept:fulfill");
  request.add("adept:user", account.userUuid);
  request.add("adept:device", account.deviceUuid);
  request.add("adept:deviceType", account.deviceType);
  const size_t tokenAt = request.children.size();
  request.children.push_back(*token);
  xml::Node& target = request.children.emplace_back(std::string("adept:targetDevice"));
  describeDevice(account, target);
  xml::Node& activation = target.children.emplace_back(std::string("adept:activationToken"));
  activation.add("adept:user", account.userUuid);
  activation.add("adept:device", account.deviceUuid);

  // The signature leaves out the distributor's hmac, which goes back in after.
  std::string hmac;
  if (!xml::take(request, "hmac", hmac)) return Error::Reply;
  if (!sign(account, request)) return Error::NotActivated;
  request.children[tokenAt].add("hmac", hmac);

  if (const Status status = authorizeOperator(account, operatorUrl, false); !status.ok()) return status;
  NodePtr reply;
  Status status = post(operatorUrl + "/Fulfill", request, reply);
  if (status.error == Error::Server && status.code.rfind("E_ADEPT_DISTRIBUTOR_AUTH", 0) == 0) {
    if (const Status retried = authorizeOperator(account, operatorUrl, true); !retried.ok()) return retried;
    status = post(operatorUrl + "/Fulfill", request, reply);
  }
  if (!status.ok()) return status;

  const xml::Node* item = xml::find(*reply, "resourceItemInfo");
  const xml::Node* license = item ? xml::child(*item, "licenseToken") : nullptr;
  std::string licenseUrl;
  if (!license || !required(xml::child(*item, "src"), grant.url) ||
      !required(xml::find(*license, "licenseURL"), licenseUrl)) {
    return Error::Reply;
  }
  std::string certificate;
  if (status = serviceCertificate(account, operatorUrl, licenseUrl, certificate); !status.ok()) return status;

  xml::Node rights = message("adept:rights");
  xml::Node& copy = rights.children.emplace_back(*license);
  if (!copy.findAttribute("xmlns")) copy.attribute("xmlns", ADEPT_NS);
  xml::Node& service = rights.children.emplace_back(std::string("adept:licenseServiceInfo"));
  service.add("adept:licenseURL", licenseUrl);
  service.add("adept:certificate", certificate);
  grant.rights = xml::serialize(rights);
  if (status = openRights(account, grant.rights, grant.key, grant.expires); !status.ok()) return status;
  notify(account, *reply);
  return platform_.cancelled() ? Status(Error::Cancelled) : Status();
}

Status AdeptClient::openRights(const Account& account, const std::string& rights, uint8_t (&key)[16],
                               int64_t& expires) {
  const NodePtr license = xml::parse(rights);
  if (!license) return Error::License;
  Bytes licenseKey = unbase64(account.privateLicenseKey);
  const Status status = contentKey(*license, account.userUuid, licenseKey, platform_.crypto, key);
  wipe(licenseKey.data(), licenseKey.size());
  if (!status.ok()) return status;
  expires = licenseExpiry(*license);
  return {};
}

}  // namespace libby
