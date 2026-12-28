#include "AdeptAccount.h"

#include <ArduinoJson.h>

#include <algorithm>

#include "Codec.h"

namespace libby {

namespace {

constexpr size_t MAX_ACCOUNT_BYTES = 96 * 1024;
constexpr char CREDENTIAL_HEADER[] = "FREEINK-CONTENT-KEY 1";

struct Field {
  const char* key;
  std::string Account::* member;
};
constexpr Field DEVICE_FIELDS[] = {
    {"serial", &Account::serial},           {"fingerprint", &Account::fingerprint},
    {"deviceClass", &Account::deviceClass}, {"deviceType", &Account::deviceType},
    {"deviceName", &Account::deviceName},   {"hobbes", &Account::hobbes},
    {"clientOS", &Account::clientOS},       {"clientLocale", &Account::clientLocale},
};
constexpr Field ACT_FIELDS[] = {
    {"acsServer", &Account::acsServer},
    {"authURL", &Account::authUrl},
    {"userInfoURL", &Account::userInfoUrl},
    {"activationURL", &Account::activationUrl},
    {"certificate", &Account::certificate},
    {"authenticationCertificate", &Account::authenticationCertificate},
    {"username", &Account::username},
    {"userUuid", &Account::userUuid},
    {"deviceUuid", &Account::deviceUuid},
    {"licenseCertificate", &Account::licenseCertificate},
    {"privateLicenseKey", &Account::privateLicenseKey},
    {"signingKey", &Account::signingKey},
    {"signingCert", &Account::signingCert},
};

std::string text(const JsonVariantConst value) {
  return value.is<const char*>() ? std::string(value.as<const char*>()) : std::string();
}

void readSession(const JsonVariantConst session, Account& account) {
  account.salt = text(session["salt"]);
  for (const Field& field : DEVICE_FIELDS) account.*field.member = text(session["device"][field.key]);
  const JsonVariantConst act = session["act"];
  for (const Field& field : ACT_FIELDS) account.*field.member = text(act[field.key]);
  for (const JsonVariantConst url : act["operatorUrls"].as<JsonArrayConst>()) account.operatorUrls.push_back(text(url));
  for (const JsonPairConst entry : act["licenseServiceCerts"].as<JsonObjectConst>()) {
    account.licenseServiceCerts.emplace_back(entry.key().c_str(), text(entry.value()));
  }
}

void writeSession(const Account& account, const JsonObject session) {
  session["salt"] = account.salt;
  const JsonObject device = session["device"].to<JsonObject>();
  for (const Field& field : DEVICE_FIELDS) device[field.key] = account.*field.member;
  if (account.authUrl.empty() && account.userUuid.empty()) {
    session["act"] = nullptr;
    return;
  }
  const JsonObject act = session["act"].to<JsonObject>();
  for (const Field& field : ACT_FIELDS) {
    if (!(account.*field.member).empty()) act[field.key] = account.*field.member;
  }
  const JsonArray urls = act["operatorUrls"].to<JsonArray>();
  for (const std::string& url : account.operatorUrls) urls.add(url);
  const JsonObject certs = act["licenseServiceCerts"].to<JsonObject>();
  for (const auto& [url, certificate] : account.licenseServiceCerts) certs[url] = certificate;
}

}  // namespace

// Changing any of these would describe another device to the service.
void Account::describeClient() {
  const std::pair<std::string&, const char*> defaults[] = {
      {deviceClass, "Desktop"}, {deviceType, "standalone"}, {deviceName, "browser"},    {hobbes, "10.0.4"},
      {clientOS, "Linux"},      {clientLocale, "en_US"},    {acsServer, ADEPT_SERVICE}, {activationUrl, ADEPT_SERVICE},
  };
  for (const auto& [value, fallback] : defaults) {
    if (value.empty()) value = fallback;
  }
}

bool AccountStore::parseCredential(const std::string& data, Account& account) {
  account = {};
  if (data.rfind("FREEINK-CONTENT-KEY", 0) != 0) return false;
  std::string state, legacyKey, legacyCert;
  size_t at = data.find('\n');
  while (at != std::string::npos && ++at < data.size()) {
    const size_t end = data.find('\n', at);
    std::string line = data.substr(at, end == std::string::npos ? end : end - at);
    at = end;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t colon = line.find(": ");
    if (colon == std::string::npos || colon == 0) continue;
    const std::string key = line.substr(0, colon);
    const std::string value = line.substr(colon + 2);
    if (key == "devicesalt") {
      account.salt = value;
    } else if (key == "protectedContentState") {
      state = value;
    } else if (key == "signingKeyPkcs8") {
      legacyKey = value;
    } else if (key == "signingCertDer") {
      legacyCert = value;
    }
    for (const Field& field : DEVICE_FIELDS) {
      if (key == field.key) account.*field.member = value;
    }
    for (const Field& field : ACT_FIELDS) {
      if (key == field.key) account.*field.member = value;
    }
  }

  if (!state.empty()) {
    const Bytes json = unbase64(state);
    JsonDocument doc;
    if (json.empty() || deserializeJson(doc, json.data(), json.size()) || doc["version"] != 1) return false;
    account = {};
    readSession(doc["session"], account);
    account.describeClient();
    return account.activated();
  }
  // An older layout kept every value on its own line.
  if (!legacyKey.empty() || !legacyCert.empty()) {
    account.signingKey = legacyKey;
    account.signingCert = legacyCert;
  }
  account.describeClient();
  return account.activated();
}

std::string AccountStore::formatCredential(const Account& account) {
  JsonDocument doc;
  doc["version"] = 1;
  writeSession(account, doc["session"].to<JsonObject>());
  if (doc.overflowed()) return {};
  std::string json;
  serializeJson(doc, json);
  std::string out = CREDENTIAL_HEADER;
  const std::pair<const char*, const std::string&> lines[] = {
      {"username", account.username},       {"userUuid", account.userUuid},
      {"deviceUuid", account.deviceUuid},   {"serial", account.serial},
      {"fingerprint", account.fingerprint}, {"privateLicenseKey", account.privateLicenseKey},
      {"devicesalt", account.salt},
  };
  for (const auto& [key, value] : lines) out.append("\n").append(key).append(": ").append(value);
  out.append("\nprotectedContentState: ");
  out += base64(reinterpret_cast<const uint8_t*>(json.data()), json.size());
  out += '\n';
  return out;
}

bool AccountStore::parseCheckpoint(const std::string& json, Checkpoint& checkpoint) {
  checkpoint = {};
  JsonDocument doc;
  if (deserializeJson(doc, json) || doc["version"] != 1) return false;
  checkpoint.deviceId = text(doc["deviceId"]);
  if (checkpoint.deviceId.empty()) checkpoint.deviceId = text(doc["hardwareMac"]);
  checkpoint.account = text(doc["account"]);
  checkpoint.lastError = text(doc["lastError"]);
  const std::string phase = text(doc["phase"]);
  checkpoint.requested = phase == "requested";
  if (!checkpoint.requested && phase != "identity") return false;
  readSession(doc["session"], checkpoint.session);
  checkpoint.session.describeClient();
  if (checkpoint.deviceId.empty() || checkpoint.account.empty() || !checkpoint.session.hasIdentity()) return false;
  const bool needsKeys = checkpoint.requested || !checkpoint.session.deviceUuid.empty();
  return !needsKeys || checkpoint.session.hasKeys();
}

std::string AccountStore::formatCheckpoint(const Checkpoint& checkpoint) {
  JsonDocument doc;
  doc["version"] = 1;
  doc["deviceId"] = checkpoint.deviceId;
  doc["account"] = checkpoint.account;
  doc["phase"] = checkpoint.requested ? "requested" : "identity";
  writeSession(checkpoint.session, doc["session"].to<JsonObject>());
  if (!checkpoint.lastError.empty()) doc["lastError"] = checkpoint.lastError;
  if (doc.overflowed()) return {};
  std::string json;
  serializeJson(doc, json);
  return json;
}

AccountStore::AccountStore(Files& files, const std::string& pluginDir) : files_(files) {
  if (!pluginDir.empty()) {
    credentialPaths_.push_back(pluginDir + "/content.key");
    checkpointPaths_.push_back(pluginDir + "/activation.json");
  }
  credentialPaths_.push_back("/.crosspoint/content.key");
  checkpointPaths_.push_back("/.crosspoint/content-activation.json");
}

Files::Read AccountStore::readFirst(const std::vector<std::string>& paths, std::string& data, std::string& found) {
  for (const std::string& path : paths) {
    const Files::Read read = files_.read(path, MAX_ACCOUNT_BYTES, data);
    if (read == Files::Read::Missing) continue;
    found = path;
    return read;
  }
  return Files::Read::Missing;
}

const Account* AccountStore::identity() const {
  if (hasCheckpoint_) return &checkpoint_.session;
  return account_.salt.empty() && account_.serial.empty() && account_.fingerprint.empty() ? nullptr : &account_;
}

AccountState AccountStore::load() {
  account_ = {};
  hasCheckpoint_ = false;
  std::string data, found;
  const Files::Read credential = readFirst(credentialPaths_, data, found);
  if (credential == Files::Read::Failed) return AccountState::Damaged;
  const bool credentialKnown = credential == Files::Read::Ok;
  if (credentialKnown && parseCredential(data, account_)) return AccountState::Ready;
  // Without signing keys the file is an older one that only opens books.
  const bool torn = credentialKnown && (data.rfind("FREEINK-CONTENT-KEY", 0) != 0 ||
                                        data.find("\nprotectedContentState: ") != std::string::npos ||
                                        data.find("\nsigningKeyPkcs8: ") != std::string::npos);

  const Files::Read progress = readFirst(checkpointPaths_, data, found);
  if (progress == Files::Read::Failed) return AccountState::Damaged;
  if (progress == Files::Read::Ok) {
    if (!parseCheckpoint(data, checkpoint_)) return AccountState::Damaged;
    hasCheckpoint_ = true;
    if (checkpoint_.session.activated()) {
      if (checkpoint_.session.username.empty()) checkpoint_.session.username = checkpoint_.account;
      // The account works from memory even if this write fails; the next load retries it.
      saveCredential(checkpoint_.session);
      return AccountState::Ready;
    }
    if (checkpoint_.pending()) return AccountState::Pending;
  }
  return torn ? AccountState::Damaged : AccountState::Missing;
}

bool AccountStore::saveCheckpoint(const Checkpoint& checkpoint) {
  const std::string json = formatCheckpoint(checkpoint);
  if (json.empty()) return false;
  // Keep one checkpoint: continue the file that load() found.
  std::string path = checkpointPaths_.front();
  for (const std::string& candidate : checkpointPaths_) {
    if (files_.exists(candidate)) {
      path = candidate;
      break;
    }
  }
  std::string written;
  if (!files_.write(path, json) || files_.read(path, MAX_ACCOUNT_BYTES, written) != Files::Read::Ok ||
      written != json) {
    return false;
  }
  checkpoint_ = checkpoint;
  hasCheckpoint_ = true;
  return true;
}

bool AccountStore::saveCaches() const {
  for (const auto& path : credentialPaths_) {
    std::string data;
    const auto result = files_.read(path, MAX_ACCOUNT_BYTES, data);
    if (result == Files::Read::Missing) continue;
    Account saved;
    if (result != Files::Read::Ok || !parseCredential(data, saved) || saved.deviceUuid != account_.deviceUuid ||
        saved.userUuid != account_.userUuid)
      return false;
    if (saved.operatorUrls == account_.operatorUrls && saved.licenseServiceCerts == account_.licenseServiceCerts)
      return true;
    saved.operatorUrls = account_.operatorUrls;
    saved.licenseServiceCerts = account_.licenseServiceCerts;
    data = formatCredential(saved);
    return !data.empty() && data.size() <= MAX_ACCOUNT_BYTES && files_.write(path, data);
  }
  return false;
}

bool AccountStore::saveCredential(const Account& account) {
  account_ = account;
  const std::string data = formatCredential(account);
  if (data.empty() || data.size() > MAX_ACCOUNT_BYTES) return false;
  std::string path = credentialPaths_.back();
  for (const std::string& candidate : credentialPaths_) {
    if (!files_.exists(candidate)) continue;
    path = candidate;
    // An older file still opens books on other firmware; keep it.
    const std::string kept = path + ".old";
    if (!files_.exists(kept) && !files_.replace(path, kept)) return false;
    break;
  }
  std::string written;
  return files_.write(path, data) && files_.read(path, MAX_ACCOUNT_BYTES, written) == Files::Read::Ok &&
         written == data;
}

}  // namespace libby
