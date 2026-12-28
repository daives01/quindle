#include "Shelf.h"

#include <ArduinoJson.h>
#include <Memory.h>

#include "AdeptClient.h"
#include "Codec.h"
#include "util/StringUtils.h"

namespace libby {

namespace {

constexpr char CACHE_PATH[] = "/.crosspoint/libby-loans.json";
constexpr size_t MAX_CACHE_BYTES = 256 * 1024;
constexpr size_t MAX_RIGHTS_BYTES = 128 * 1024;
constexpr size_t MAX_NAME_BYTES = 100;
// Libby and the licence may disagree about the end by some hours. A larger gap
// means that the loan was renewed or borrowed again.
constexpr int64_t DUE_TOLERANCE_S = 36 * 3600;

std::string text(const JsonVariantConst value) {
  return value.is<const char*>() ? std::string(value.as<const char*>()) : std::string();
}

}  // namespace

bool Shelf::load() {
  std::string json;
  if (platform_.files.read(CACHE_PATH, MAX_CACHE_BYTES, json) != Files::Read::Ok) return false;
  JsonDocument doc;
  if (deserializeJson(doc, json) || doc["version"] != 1) return false;
  loans_.clear();
  for (const JsonVariantConst item : doc["loans"].as<JsonArrayConst>()) {
    Loan loan;
    loan.id = text(item["id"]);
    loan.card = text(item["card"]);
    loan.title = text(item["title"]);
    loan.author = text(item["author"]);
    loan.format = text(item["format"]);
    loan.due = item["due"].as<int64_t>();
    loan.path = text(item["path"]);
    if (!loan.id.empty()) loans_.push_back(std::move(loan));
  }
  holds_.clear();
  for (const JsonVariantConst item : doc["holds"].as<JsonArrayConst>()) {
    holds_.push_back({text(item["title"]), text(item["author"]), item["wait"] | -1, item["ready"] | false});
  }
  return true;
}

bool Shelf::save() const {
  JsonDocument doc;
  doc["version"] = 1;
  const JsonArray items = doc["loans"].to<JsonArray>();
  for (const Loan& loan : loans_) {
    const JsonObject item = items.add<JsonObject>();
    item["id"] = loan.id;
    item["card"] = loan.card;
    item["title"] = loan.title;
    item["author"] = loan.author;
    item["format"] = loan.format;
    item["due"] = loan.due;
    if (!loan.path.empty()) item["path"] = loan.path;
  }
  const JsonArray holds = doc["holds"].to<JsonArray>();
  for (const Hold& hold : holds_) {
    const JsonObject item = holds.add<JsonObject>();
    item["title"] = hold.title;
    item["author"] = hold.author;
    item["wait"] = hold.waitDays;
    item["ready"] = hold.ready;
  }
  if (doc.overflowed() || measureJson(doc) > MAX_CACHE_BYTES) return false;
  std::string json;
  serializeJson(doc, json);
  return platform_.files.write(CACHE_PATH, json);
}

// Replaces the key with an expired blank one, so the reader says that the loan
// is over. The book itself stays, like any other expired loan.
bool Shelf::lock(const std::string& path) {
  Files& files = platform_.files;
  if (!files.exists(path)) return true;
  constexpr uint8_t BLANK[16] = {};
  if (!files.writeKey(path, BLANK, 1)) return false;
  const std::string rights = path + ".rights";
  return !files.exists(rights) || files.remove(rights);
}

bool Shelf::update(std::vector<Loan> loans, std::vector<Hold> holds, const Coverage& coverage) {
  for (const Loan& known : loans_) {
    if (known.path.empty() || known.isOpenFormat() || !coverage.ended(known)) continue;
    if (!lock(known.path)) return false;
  }
  for (Loan& loan : loans) {
    for (const Loan& known : loans_) {
      if (known.id == loan.id && known.card == loan.card) loan.path = known.path;
    }
  }
  loans_.swap(loans);
  holds_.swap(holds);
  if (save()) return true;
  loans_.swap(loans);
  holds_.swap(holds);
  return false;
}

bool Shelf::onReader(const Loan& loan) const {
  if (loan.path.empty() || !platform_.files.exists(loan.path)) return false;
  if (loan.isOpenFormat()) return true;
  int64_t expires = 0;
  if (!platform_.files.readKeyExpiry(loan.path, expires)) return false;
  if (expires == 0) return true;
  const int64_t now = platform_.nowMs() / 1000;
  return (now <= 0 || expires > now) && expires + DUE_TOLERANCE_S >= loan.due;
}

void Shelf::adopt(const Account* account, AdeptClient& adept) {
  bool changed = false;
  for (Loan& loan : loans_) {
    if (loan.isOpenFormat() || loan.due == 0 || (!loan.path.empty() && platform_.files.exists(loan.path))) continue;
    const std::string name = StringUtils::sanitizeFilename(loan.title, MAX_NAME_BYTES) + ".epub";
    for (const std::string& folder : {folder_, std::string("/Libby")}) {
      const std::string path = folder + "/" + name;
      std::string rights;
      if (!platform_.files.exists(path) ||
          platform_.files.read(path + ".rights", MAX_RIGHTS_BYTES, rights) != Files::Read::Ok) {
        continue;
      }
      int64_t expires = 0;
      if (!platform_.files.readKeyExpiry(path, expires)) {
        uint8_t key[16];
        const bool opened = account && adept.openRights(*account, rights, key, expires).ok() &&
                            platform_.files.writeKey(path, key, expires);
        wipe(key, sizeof(key));
        if (!opened) continue;
      }
      const int64_t gap = expires - loan.due;
      if (gap < -DUE_TOLERANCE_S || gap > DUE_TOLERANCE_S) continue;
      loan.path = path;
      changed = true;
      break;
    }
  }
  if (changed) save();
}

std::string Shelf::newPath(const std::string& title) const {
  const std::string stem = folder_ + "/" + StringUtils::sanitizeFilename(title, MAX_NAME_BYTES);
  for (int n = 1; n < 100; n++) {
    const std::string path = stem + (n == 1 ? "" : " (" + std::to_string(n) + ")") + ".epub";
    if (!platform_.files.exists(path) && !platform_.files.exists(path + ".rights") &&
        !platform_.files.exists(path + ".key") && !platform_.files.exists(path + ".part") &&
        !platform_.files.exists(path + ".rights.tmp"))
      return path;
  }
  return {};
}

Status Shelf::download(const size_t index, LibbyClient& client, AdeptClient& adept, Account* account) {
  if (index >= loans_.size()) return Error::Reply;
  Loan& loan = loans_[index];
  Files& files = platform_.files;
  Grant grant;
  if (loan.isOpenFormat()) {
    if (const Status status = client.fulfillmentUrl(loan, grant.url); !status.ok()) return status;
  } else {
    if (!account) return Error::NotActivated;
    std::string acsm;
    if (Status status = client.fetchAcsm(loan, acsm); !status.ok()) return status;
    if (Status status = adept.fulfill(*account, acsm, grant); !status.ok()) return status;
    if (grant.expires != 0 && grant.expires <= platform_.nowMs() / 1000) return Error::Expired;
  }

  std::string path = newPath(loan.title);
  if (path.empty()) return Error::Card;
  const std::string part = path + ".part";
  Status status = platform_.http.download(grant.url, part);
  if (status.ok() && platform_.cancelled()) status = Error::Cancelled;
  if (status.ok() && !files.isEpub(part)) status = Error::Reply;
  if (!status.ok()) {
    files.remove(part);
    return status;
  }

  // The licence and key go first, so a book never appears without them.
  const bool licensed = loan.isOpenFormat() ||
                        (files.write(path + ".rights", grant.rights) && files.writeKey(path, grant.key, grant.expires));
  if (licensed && files.replace(part, path)) {
    loan.path.swap(path);
    if (save()) return {};
    loan.path.swap(path);
    if (!files.remove(path)) return Error::Card;
  } else {
    files.remove(part);
  }
  files.remove(path + ".rights");
  files.remove(path + ".key");
  return Error::Card;
}

}  // namespace libby
