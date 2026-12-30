#include "LibbyClient.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cstring>

#include "Codec.h"

namespace libby {

namespace {

constexpr char CLIENT_VERSION[] = "d:22.0.3";
constexpr size_t MAX_SESSION_BYTES = 32 * 1024;
// A sync carries every card, loan and hold with its artwork.
constexpr size_t MAX_SYNC_BYTES = 2 * 1024 * 1024;
constexpr size_t MAX_LOANS = 200;
constexpr size_t MAX_CARDS = 50;
constexpr size_t MAX_FIELD = 300;
// A token lasts a week.
constexpr int64_t RENEW_BEFORE_S = 4 * 24 * 3600;

// Reader formats, best first. Open books need no licence.
constexpr const char* FORMATS[] = {"ebook-epub-open", "ebook-epub-adobe"};

std::string text(const JsonVariantConst value) {
  if (value.is<const char*>()) return value.as<const char*>();
  if (value.is<int64_t>()) return std::to_string(value.as<int64_t>());
  return {};
}

// Cut long names between characters.
std::string clip(std::string value) {
  if (value.size() <= MAX_FIELD) return value;
  size_t end = MAX_FIELD;
  while (end > 0 && (static_cast<unsigned char>(value[end]) & 0xC0) == 0x80) end--;
  value.resize(end);
  return value;
}

std::string resultCode(const std::string& body) {
  JsonDocument filter;
  filter["result"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return {};
  std::string code = text(doc["result"]);
  const bool plain = code.size() <= 60 && std::all_of(code.begin(), code.end(), [](const unsigned char c) {
                       return isalnum(c) || c == '_' || c == '-';
                     });
  return plain ? code : std::string();
}

struct Token {
  std::string chip;     // the first part of the chip id
  int64_t expires = 0;  // epoch seconds, 0 when unknown
};

Token readToken(const std::string& identity) {
  const size_t first = identity.find('.');
  if (first == std::string::npos) return {};
  const size_t second = identity.find('.', first + 1);
  std::string payload = identity.substr(first + 1, second == std::string::npos ? second : second - first - 1);
  std::replace(payload.begin(), payload.end(), '-', '+');
  std::replace(payload.begin(), payload.end(), '_', '/');
  const Bytes json = unbase64(payload);
  JsonDocument filter;
  filter["chip"]["id"] = true;
  filter["exp"] = true;
  JsonDocument doc;
  if (json.empty() || deserializeJson(doc, json.data(), json.size(), DeserializationOption::Filter(filter))) return {};
  const std::string id = text(doc["chip"]["id"]);
  return {id.substr(0, id.find('-')), doc["exp"] | int64_t{0}};
}

std::string pickFormat(const JsonArrayConst formats) {
  bool anyLocked = false;
  for (const JsonVariantConst format : formats) anyLocked = anyLocked || format["isLockedIn"].as<bool>();
  for (const char* wanted : FORMATS) {
    for (const JsonVariantConst format : formats) {
      if (text(format["id"]) == wanted && (!anyLocked || format["isLockedIn"].as<bool>())) return wanted;
    }
  }
  return {};
}

std::string hostOf(const std::string& url) {
  if (url.rfind("https://", 0) != 0) return {};
  std::string host = url.substr(8, url.find_first_of("/?#", 8) - 8);
  if (host.find('@') != std::string::npos) return {};
  host.resize(std::min(host.size(), host.find(':')));
  std::transform(host.begin(), host.end(), host.begin(), [](const unsigned char c) { return tolower(c); });
  return host;
}

}  // namespace

bool Coverage::ended(const Loan& loan) const {
  return std::find(cards.begin(), cards.end(), loan.card) != cards.end() &&
         std::find(loans.begin(), loans.end(), std::make_pair(loan.card, loan.id)) == loans.end();
}

LibbyClient::LibbyClient(Platform& platform, std::string base) : platform_(platform), base_(std::move(base)) {}

Status LibbyClient::load() {
  std::string json;
  const Files::Read read = platform_.files.read(LIBBY_SESSION_PATH, MAX_SESSION_BYTES, json);
  if (read == Files::Read::Failed) return Error::Card;
  if (read == Files::Read::Missing) return Error::NotLinked;
  JsonDocument doc;
  if (deserializeJson(doc, json)) return Error::NotLinked;
  identity_ = text(doc["identity"]);
  chipId_ = text(doc["chipId"]);
  cards_.clear();
  for (const JsonVariantConst card : doc["cards"].as<JsonArrayConst>()) {
    if (cards_.size() < MAX_CARDS) cards_.emplace_back(text(card["name"]), text(card["library"]));
  }
  return linked() ? Status() : Status(Error::NotLinked);
}

bool LibbyClient::save() {
  if (!persist_) return true;
  JsonDocument doc;
  doc["identity"] = identity_;
  doc["chipId"] = chipId_;
  const JsonArray cards = doc["cards"].to<JsonArray>();
  for (const auto& [name, library] : cards_) {
    const JsonObject card = cards.add<JsonObject>();
    card["name"] = name;
    card["library"] = library;
  }
  if (doc.overflowed()) return false;
  std::string json;
  serializeJson(doc, json);
  return platform_.files.write(LIBBY_SESSION_PATH, json);
}

// Libby derives this value from the token and its server checks it.
std::string LibbyClient::acceptLanguage(const std::string& identity, const std::string& chipId) {
  const std::string seed = !identity.empty() ? identity
                           : !chipId.empty() ? "xxxxxx" + chipId
                                             : std::string("cudlkahllcnsjxhbmddl");
  std::string picked;
  size_t letters = 0;
  for (auto it = seed.rbegin(); it != seed.rend() && letters < 6; ++it) {
    if (*it < 'a' || *it > 'z') continue;
    if (letters++ >= 4) picked += *it;
  }
  return picked;
}

// The session token goes to Libby and its parent company only.
bool LibbyClient::mayAuthorize(const std::string& url) const {
  if (url.rfind(base_ + "/", 0) == 0) return true;
  const std::string host = hostOf(url);
  for (const char* domain : {"libbyapp.com", "overdrive.com"}) {
    const size_t length = strlen(domain);
    if (host == domain || (host.size() > length && host.compare(host.size() - length, length, domain) == 0 &&
                           host[host.size() - length - 1] == '.')) {
      return true;
    }
  }
  return false;
}

Status LibbyClient::rechip(const bool authenticated) {
  Request request;
  request.method = "POST";
  request.url = base_ + "/chip?c=" + percentEncode(CLIENT_VERSION) + "&s=0";
  if (authenticated) {
    const std::string chip = readToken(identity_).chip;
    if (!chip.empty()) request.url += "&v=" + percentEncode(chip);
  }
  request.headers = {{"Accept", "application/json"},
                     {"Origin", "https://libbyapp.com"},
                     {"Referer", "https://libbyapp.com/"},
                     {"Sec-Fetch-Dest", "empty"},
                     {"Sec-Fetch-Mode", "cors"},
                     {"Sec-Fetch-Site", "same-site"},
                     {"Cache-Control", "no-cache"},
                     {"Accept-Language", acceptLanguage(authenticated ? identity_ : "", chipId_)}};
  if (authenticated) request.headers.emplace_back("Authorization", "Bearer " + identity_);
  const Reply reply = platform_.http.send(request);
  if (platform_.cancelled()) return Error::Cancelled;
  if (reply.status < 0) return Error::Network;
  if (!reply.ok()) {
    const std::string code = resultCode(reply.body);
    // Libby no longer knows this token. Only linking again helps.
    if (authenticated && code == "missing_chip") return {Error::NotLinked, code};
    return {code == "client_upgrade_required" ? Error::Outdated : Error::Server, code};
  }
  JsonDocument doc;
  if (deserializeJson(doc, reply.body) || text(doc["identity"]).empty()) return Error::Reply;
  identity_ = text(doc["identity"]);
  chipId_ = text(doc["chip"]);
  return {};
}

Status LibbyClient::call(const char* method, const std::string& url, const std::string& body, const char* accept,
                         Reply& reply, bool repeatable) {
  for (int attempt = 0;; attempt++) {
    Request request;
    request.method = method;
    request.repeatable = repeatable;
    request.url = url;
    request.body = body;
    request.maxReply = MAX_SYNC_BYTES;
    request.headers = {
        {"Accept", accept},           {"Origin", "https://libbyapp.com"}, {"Referer", "https://libbyapp.com/"},
        {"Sec-Fetch-Dest", "empty"},  {"Sec-Fetch-Mode", "cors"},         {"Sec-Fetch-Site", "same-site"},
        {"Cache-Control", "no-cache"}};
    if (mayAuthorize(url)) request.headers.emplace_back("Authorization", "Bearer " + identity_);
    if (!body.empty()) request.headers.emplace_back("Content-Type", "application/json");
    reply = platform_.http.send(request);
    if (platform_.cancelled()) return Error::Cancelled;
    if (reply.status < 0) return Error::Network;
    if (reply.ok()) return {};
    const std::string code = resultCode(reply.body);
    // The old token can be traded for a new one.
    if (attempt == 0 && reply.status == 403 && code == "missing_chip") {
      if (const Status renewed = rechip(true); !renewed.ok()) return renewed;
      if (!save()) return Error::Card;
      continue;
    }
    if (code == "client_upgrade_required") return {Error::Outdated, code};
    return {Error::Server, code.empty() ? "HTTP " + std::to_string(reply.status) : code};
  }
}

Status LibbyClient::startLink(std::string& code) {
  persist_ = false;
  if (const Status status = rechip(false); !status.ok()) return status;
  Reply reply;
  const Status status = call("GET", base_ + "/chip/clone/code?code=&role=pointer", "", "application/json", reply);
  if (!status.ok()) return status;
  JsonDocument doc;
  if (deserializeJson(doc, reply.body)) return Error::Reply;
  code = text(doc["code"]);
  const bool digits = !code.empty() && code.size() <= 12 &&
                      std::all_of(code.begin(), code.end(), [](const unsigned char c) { return isdigit(c); });
  return digits ? Status() : Status(Error::Reply);
}

Status LibbyClient::pollLink(const std::string& code, bool& entered) {
  entered = false;
  Reply reply;
  const Status status = call("GET", base_ + "/chip/clone/code?code=" + percentEncode(code) + "&role=pointer", "",
                             "application/json", reply, true);
  if (!status.ok()) return status;
  JsonDocument doc;
  if (deserializeJson(doc, reply.body)) return Error::Reply;
  if (text(doc["result"]) == "fulfilled") blessing_ = text(doc["blessing"]);
  entered = !blessing_.empty();
  return {};
}

Status LibbyClient::finishLink(std::vector<Loan>& loans) {
  JsonDocument doc;
  doc["blessing"] = blessing_;
  std::string body;
  serializeJson(doc, body);
  blessing_.clear();
  Reply reply;
  if (const Status status = call("POST", base_ + "/chip/clone", body, "application/json", reply); !status.ok()) {
    return status;
  }
  // Only a token minted after the clone carries the cards.
  if (const Status status = rechip(true); !status.ok()) return status;
  if (const Status status = sync(loans); !status.ok()) return status;
  persist_ = true;
  return save() ? Status() : Status(Error::Card);
}

Status LibbyClient::parseSync(const std::string& json, std::vector<Loan>& loans, std::vector<Hold>& holds,
                              std::vector<std::pair<std::string, std::string>>& cards, Coverage& coverage) {
  JsonDocument filter;
  JsonObject card = filter["cards"].add<JsonObject>();
  card["cardId"] = true;
  card["advantageKey"] = true;
  card["library"]["name"] = true;
  card["libraryName"] = true;
  JsonObject loan = filter["loans"].add<JsonObject>();
  for (const char* key : {"id", "cardId", "title", "firstCreatorName", "expireDate"}) loan[key] = true;
  loan["type"]["id"] = true;
  JsonObject format = loan["formats"].add<JsonObject>();
  format["id"] = true;
  format["isLockedIn"] = true;
  JsonObject hold = filter["holds"].add<JsonObject>();
  for (const char* key : {"title", "firstCreatorName", "estimatedWaitDays", "isAvailable"}) hold[key] = true;
  hold["type"]["id"] = true;

  // With a filter the parser skips over an HTML page without an error. Such a
  // page must not look like an account without cards.
  const size_t first = json.find_first_not_of(" \t\r\n");
  if (first == std::string::npos || json[first] != '{') return Error::Reply;
  JsonDocument doc;
  if (deserializeJson(doc, json, DeserializationOption::Filter(filter))) return Error::Reply;
  coverage = {};
  // Without a list of loans, none can be said to have ended.
  const bool listed = doc["loans"].is<JsonArrayConst>();
  cards.clear();
  for (const JsonVariantConst item : doc["cards"].as<JsonArrayConst>()) {
    if (cards.size() == MAX_CARDS) break;
    std::string library = text(item["library"]["name"]);
    if (library.empty()) library = text(item["libraryName"]);
    cards.emplace_back(clip(text(item["advantageKey"])), clip(library));
    if (listed) coverage.cards.push_back(text(item["cardId"]));
  }
  if (cards.empty()) return Error::NotLinked;

  loans.clear();
  for (const JsonVariantConst item : doc["loans"].as<JsonArrayConst>()) {
    coverage.loans.emplace_back(text(item["cardId"]), text(item["id"]));
  }
  for (const JsonVariantConst item : doc["loans"].as<JsonArrayConst>()) {
    if (loans.size() == MAX_LOANS) break;
    if (!item["type"].isNull() && text(item["type"]["id"]) != "ebook") continue;
    Loan entry;
    entry.id = text(item["id"]);
    entry.card = text(item["cardId"]);
    entry.format = pickFormat(item["formats"].as<JsonArrayConst>());
    if (entry.id.empty() || entry.card.empty() || entry.format.empty()) continue;
    entry.title = clip(text(item["title"]));
    entry.author = clip(text(item["firstCreatorName"]));
    if (!parseTime(text(item["expireDate"]), entry.due)) entry.due = 0;
    loans.push_back(std::move(entry));
  }

  // An answer without the list says nothing about the holds already known.
  if (!doc["holds"].is<JsonArrayConst>()) return {};
  holds.clear();
  for (const JsonVariantConst item : doc["holds"].as<JsonArrayConst>()) {
    if (holds.size() == MAX_LOANS) break;
    if (!item["type"].isNull() && text(item["type"]["id"]) != "ebook") continue;
    Hold entry;
    entry.title = clip(text(item["title"]));
    if (entry.title.empty()) continue;
    entry.author = clip(text(item["firstCreatorName"]));
    entry.ready = item["isAvailable"] | false;
    entry.waitDays = std::max(-1, item["estimatedWaitDays"] | -1);
    holds.push_back(std::move(entry));
  }
  return {};
}

Status LibbyClient::sync(std::vector<Loan>& loans) {
  const int64_t now = platform_.nowMs() / 1000;
  const int64_t expires = readToken(identity_).expires;
  if (now > 0 && expires > now && expires - now < RENEW_BEFORE_S) {
    // The current token still works if this fails.
    if (rechip(true).ok() && !save()) return Error::Card;
    if (platform_.cancelled()) return Error::Cancelled;
  }
  Reply reply;
  if (const Status status = call("GET", base_ + "/chip/sync", "", "application/json", reply, true); !status.ok()) {
    return status;
  }
  return parseSync(reply.body, loans, holds_, cards_, coverage_);
}

Status LibbyClient::fulfillmentUrl(const Loan& loan, std::string& url) {
  Reply reply;
  const Status status = call("GET",
                             base_ + "/card/" + percentEncode(loan.card) + "/loan/" + percentEncode(loan.id) +
                                 "/fulfill/" + percentEncode(loan.format),
                             "", "application/json", reply);
  if (!status.ok()) return status;
  JsonDocument doc;
  if (deserializeJson(doc, reply.body)) return Error::Reply;
  url = text(doc["fulfill"]["href"]);
  const bool secure = url.rfind("https://", 0) == 0 || url.rfind(base_ + "/", 0) == 0;
  return secure ? Status() : Status(Error::Reply);
}

Status LibbyClient::fetchAcsm(const Loan& loan, std::string& acsm) {
  std::string url;
  if (const Status status = fulfillmentUrl(loan, url); !status.ok()) return status;
  Reply reply;
  if (const Status status = call("GET", url, "", "*/*", reply); !status.ok()) return status;
  acsm = std::move(reply.body);
  return {};
}

}  // namespace libby
