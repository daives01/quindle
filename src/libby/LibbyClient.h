#pragma once

#include <string>
#include <vector>

#include "Platform.h"

// Talks to the Libby service: linking, the loan list and fulfilment links.
namespace libby {

struct Loan {
  std::string id;
  std::string card;
  std::string title;
  std::string author;
  std::string format;
  int64_t due = 0;   // epoch seconds, 0 when unknown
  std::string path;  // where this loan was saved, if it was

  bool isOpenFormat() const { return format == "ebook-epub-open"; }
};

// Which loans a sync reply covers, readable here or not.
struct Coverage {
  std::vector<std::string> cards;
  std::vector<std::pair<std::string, std::string>> loans;  // card, id

  // True only when the reply covers the loan's card: a card removed from Libby
  // says nothing about its loans.
  bool ended(const Loan& loan) const;
};

struct Hold {
  std::string title;
  std::string author;
  int waitDays = -1;  // Libby's estimate, -1 when unknown
  bool ready = false;
};

// The session file, shared with the Libby plugin.
inline constexpr char LIBBY_SESSION_PATH[] = "/.crosspoint/libby.json";

class LibbyClient {
 public:
  explicit LibbyClient(Platform& platform, std::string base = "https://sentry.libbyapp.com");

  // Loads the saved session. NotLinked when there is none.
  Status load();
  bool linked() const { return !identity_.empty() && !cards_.empty(); }

  // Linking: show `code`, then poll until `linked`. The saved session is
  // replaced only once the new one holds a library card.
  Status startLink(std::string& code);
  Status pollLink(const std::string& code, bool& entered);
  Status finishLink(std::vector<Loan>& loans);

  // Also updates holds() and coverage().
  Status sync(std::vector<Loan>& loans);
  const std::vector<Hold>& holds() const { return holds_; }
  const Coverage& coverage() const { return coverage_; }
  // The short-lived address of the book or its ACSM file.
  Status fulfillmentUrl(const Loan& loan, std::string& url);
  Status fetchAcsm(const Loan& loan, std::string& acsm);

  // Reads a sync reply. For tests.
  static Status parseSync(const std::string& json, std::vector<Loan>& loans, std::vector<Hold>& holds,
                          std::vector<std::pair<std::string, std::string>>& cards, Coverage& coverage);
  static std::string acceptLanguage(const std::string& identity, const std::string& chipId);

 private:
  Status rechip(bool authenticated);
  Status call(const char* method, const std::string& url, const std::string& body, const char* accept, Reply& reply,
              bool repeatable = false);
  bool save();
  bool mayAuthorize(const std::string& url) const;

  Platform& platform_;
  std::string base_;
  std::string identity_;
  std::string chipId_;
  std::string blessing_;
  std::vector<std::pair<std::string, std::string>> cards_;  // name, library
  std::vector<Hold> holds_;
  Coverage coverage_;
  bool persist_ = true;  // false while linking, until the new session is good
};

}  // namespace libby
