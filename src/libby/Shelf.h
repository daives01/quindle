#pragma once

#include <string>
#include <vector>

#include "AdeptAccount.h"
#include "LibbyClient.h"
#include "Platform.h"

// The borrowed books: the saved list, which of them are on the reader, and
// getting the others there.
namespace libby {

class AdeptClient;
struct Grant;

class Shelf {
 public:
  Shelf(Platform& platform, std::string folder) : platform_(platform), folder_(std::move(folder)) {}

  const std::vector<Loan>& loans() const { return loans_; }

  const std::vector<Hold>& holds() const { return holds_; }

  // The list from the last refresh. False when there is none.
  bool load();
  // Takes fresh lists, keeping the known files, and locks the books of loans
  // that ended. False if the card failed; the next refresh then tries again.
  bool update(std::vector<Loan> loans, std::vector<Hold> holds = {}, const Coverage& coverage = {});

  // True when the loan's book is on the card and opens until about its due date.
  bool onReader(const Loan& loan) const;

  // Recognizes books that the plugins saved, by title and due date. `account`
  // may be null; with it, a missing key is made again from the book's licence.
  void adopt(const Account* account, AdeptClient& adept);

  // Downloads one loan. On failure or cancel the card is as it was.
  Status download(size_t index, LibbyClient& client, AdeptClient& adept, Account* account);

  // Downloads the book of an ACSM file on the card, marks its loan if it is
  // listed, and removes the file.
  Status add(const std::string& file, AdeptClient& adept, Account& account);

  // The title in an ACSM file. Empty for any other file.
  static std::string acsmTitle(const std::string& acsm);
  static constexpr size_t MAX_ACSM_BYTES = 64 * 1024;
  static constexpr size_t MAX_NAME_BYTES = 100;

 private:
  Status store(const std::string& title, const Grant& grant, std::string& path);
  bool lock(const std::string& path);
  bool save() const;
  std::string newPath(const std::string& title) const;

  Platform& platform_;
  std::string folder_;
  std::vector<Loan> loans_;
  std::vector<Hold> holds_;
};

}  // namespace libby
