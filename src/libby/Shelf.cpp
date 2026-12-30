#include "Shelf.h"

#include <ArduinoJson.h>
#include <Memory.h>
#include <strings.h>

#include <cstring>

#include "AdeptClient.h"
#include "Codec.h"
#include "Xml.h"
#include "util/StringUtils.h"

namespace libby {

namespace {

constexpr char CACHE_PATH[] = "/.crosspoint/libby-loans.json";
constexpr size_t MAX_CACHE_BYTES = 256 * 1024;
constexpr size_t MAX_RIGHTS_BYTES = 128 * 1024;
// Libby and the licence may disagree about the end by some hours. A larger gap
// means that the loan was renewed or borrowed again.
constexpr int64_t DUE_TOLERANCE_S = 36 * 3600;

std::string text(const JsonVariantConst value) {
  return value.is<const char*>() ? std::string(value.as<const char*>()) : std::string();
}

// One of the titles may leave out the subtitle.
bool sameBook(const std::string& a, const std::string& b) {
  const std::string& shorter = a.size() < b.size() ? a : b;
  const std::string& longer = a.size() < b.size() ? b : a;
  if (shorter.empty() || strncasecmp(shorter.c_str(), longer.c_str(), shorter.size()) != 0) return false;
  if (shorter.size() == longer.size()) return true;
  const size_t next = longer.find_first_not_of(' ', shorter.size());
  return next != std::string::npos && strchr(":;(-", longer[next]);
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

// Saves the granted book under a free name. A failure leaves nothing behind.
Status Shelf::store(const std::string& title, const Grant& grant, std::string& path) {
  Files& files = platform_.files;
  path = newPath(title);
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
  const bool licensed = grant.rights.empty() ||
                        (files.write(path + ".rights", grant.rights) && files.writeKey(path, grant.key, grant.expires));
  if (licensed && files.replace(part, path)) return {};
  files.remove(part);
  files.remove(path + ".rights");
  files.remove(path + ".key");
  return Error::Card;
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
    // A file that the user put on the card comes first.
    Status refused;
    std::vector<std::string> folders = {folder_, "/"};
    if (folder_ != "/Books") folders.push_back("/Books");
    for (const std::string& folder : folders) {
      for (const std::string& file : files.list(folder, ".acsm")) {
        std::string text;
        if (files.read(file, MAX_ACSM_BYTES, text) != Files::Read::Ok || !sameBook(loan.title, acsmTitle(text)))
          continue;
        refused = add(file, adept, *account);
        if (refused.ok() || refused.error == Error::Cancelled || refused.error == Error::Network ||
            refused.error == Error::Card) {
          return refused;
        }
      }
    }
    if (refused.error == Error::Server) return refused;
    std::string acsm;
    if (Status status = client.fetchAcsm(loan, acsm); !status.ok()) return status;
    if (Status status = adept.fulfill(*account, acsm, grant); !status.ok()) return status;
    if (grant.expires != 0 && grant.expires <= platform_.nowMs() / 1000) return Error::Expired;
  }

  std::string path;
  if (Status status = store(loan.title, grant, path); !status.ok()) return status;
  loan.path.swap(path);
  if (save()) return {};
  loan.path.swap(path);
  if (!files.remove(path)) return Error::Card;
  files.remove(path + ".rights");
  files.remove(path + ".key");
  return Error::Card;
}

std::string Shelf::acsmTitle(const std::string& acsm) {
  const auto token = xml::parse(acsm);
  if (!token || !xml::isNamed(*token, "fulfillmentToken")) return {};
  const xml::Node* metadata = xml::find(*token, "metadata");
  const xml::Node* name = metadata ? xml::child(*metadata, "title") : nullptr;
  const std::string title = name ? name->content() : std::string();
  return title.empty() ? "Library book" : title;
}

Status Shelf::add(const std::string& file, AdeptClient& adept, Account& account) {
  std::string acsm;
  if (platform_.files.read(file, MAX_ACSM_BYTES, acsm) != Files::Read::Ok) return Error::Card;
  std::string title = acsmTitle(acsm);
  if (title.empty()) return Error::Reply;
  Grant grant;
  if (Status status = adept.fulfill(account, acsm, grant); !status.ok()) return status;
  if (grant.expires != 0 && grant.expires <= platform_.nowMs() / 1000) return Error::Expired;

  Loan* match = nullptr;
  for (Loan& loan : loans_) {
    const int64_t gap = loan.due == 0 ? 0 : grant.expires - loan.due;
    if (loan.isOpenFormat() || gap < -DUE_TOLERANCE_S || gap > DUE_TOLERANCE_S || !sameBook(loan.title, title))
      continue;
    match = &loan;
    title = loan.title;
    break;
  }
  std::string path;
  if (Status status = store(title, grant, path); !status.ok()) return status;
  if (match) {
    match->path = path;
    save();  // if this fails, adopt() finds the book by its title
  }
  platform_.files.remove(file);  // it works only once
  return {};
}

}  // namespace libby
