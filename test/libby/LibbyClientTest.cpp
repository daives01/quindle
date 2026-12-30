#include <gtest/gtest.h>

#include "Fakes.h"

using namespace libby;

namespace {

constexpr char SYNC[] = R"({"result":"synchronized",
 "cards":[{"cardId":"9","advantageKey":"city","library":{"name":"City Library"}}],
 "loans":[
  {"id":"1","cardId":"9","title":"Both formats","firstCreatorName":"A. Writer","expireDate":"2027-01-09T10:00:00Z",
   "type":{"id":"ebook"},"formats":[{"id":"ebook-epub-adobe"},{"id":"ebook-epub-open"},{"id":"ebook-kindle"}]},
  {"id":2,"cardId":9,"title":"Locked to Adobe","type":{"id":"ebook"},
   "formats":[{"id":"ebook-epub-adobe","isLockedIn":true},{"id":"ebook-epub-open"}]},
  {"id":"3","cardId":"9","title":"Sent to Kindle","type":{"id":"ebook"},
   "formats":[{"id":"ebook-epub-adobe"},{"id":"ebook-kindle","isLockedIn":true}]},
  {"id":"4","cardId":"9","title":"Audiobook","type":{"id":"audiobook"},"formats":[{"id":"ebook-epub-adobe"}]},
  {"id":"5","cardId":"9","title":"PDF only","formats":[{"id":"ebook-pdf-adobe"}]},
  {"id":"6","cardId":"9","title":"No type","formats":[{"id":"ebook-epub-adobe"}]},
  {"cardId":"9","title":"No id","formats":[{"id":"ebook-epub-adobe"}]}],
 "holds":[
  {"id":"7","title":"Waiting","firstCreatorName":"B. Writer","estimatedWaitDays":14,"isAvailable":false,
   "type":{"id":"ebook"}},
  {"id":"8","title":"Here","isAvailable":true,"type":{"id":"ebook"}},
  {"id":"9","title":"Spoken","type":{"id":"audiobook"}},
  {"id":"10"}]})";

const std::string* header(const Request& request, const std::string& name) {
  for (const auto& [key, value] : request.headers) {
    if (key == name) return &value;
  }
  return nullptr;
}

struct LibbyTest : testing::Test {
  World world;
  FakeHttp& http = world.http;
  LibbyClient client{world.platform};
  void link() {
    world.files.files[LIBBY_SESSION_PATH] =
        R"({"identity":"h.eyJjaGlwIjp7ImlkIjoiYWJjLWRlZiJ9fQ.s","chipId":"chip","cards":[{"name":"city","library":"City"}]})";
    ASSERT_TRUE(client.load().ok());
  }
};

TEST_F(LibbyTest, KeepsOnlyReadableLoans) {
  std::vector<Loan> loans;
  std::vector<Hold> holds;
  std::vector<std::pair<std::string, std::string>> cards;
  Coverage coverage;
  ASSERT_TRUE(LibbyClient::parseSync(SYNC, loans, holds, cards, coverage).ok());
  ASSERT_EQ(loans.size(), 3u);
  EXPECT_EQ(loans[0].format, "ebook-epub-open");
  EXPECT_EQ(loans[0].author, "A. Writer");
  EXPECT_EQ(loans[0].due, 1799488800);
  EXPECT_EQ(loans[1].id, "2");
  EXPECT_EQ(loans[1].card, "9");
  EXPECT_EQ(loans[1].format, "ebook-epub-adobe");
  EXPECT_EQ(loans[1].due, 0);
  EXPECT_EQ(loans[2].title, "No type");
  EXPECT_EQ(cards[0].second, "City Library");
  ASSERT_EQ(holds.size(), 2u);
  EXPECT_EQ(holds[0].title, "Waiting");
  EXPECT_EQ(holds[0].author, "B. Writer");
  EXPECT_EQ(holds[0].waitDays, 14);
  EXPECT_FALSE(holds[0].ready);
  EXPECT_EQ(holds[1].waitDays, -1);
  EXPECT_TRUE(holds[1].ready);
}

TEST_F(LibbyTest, KnowsWhichLoansEnded) {
  std::vector<Loan> loans;
  std::vector<Hold> holds;
  std::vector<std::pair<std::string, std::string>> cards;
  Coverage coverage;
  const auto ended = [&](const char* card, const char* id) {
    Loan loan;
    loan.card = card;
    loan.id = id;
    return coverage.ended(loan);
  };
  ASSERT_TRUE(LibbyClient::parseSync(SYNC, loans, holds, cards, coverage).ok());
  EXPECT_FALSE(ended("9", "2"));
  EXPECT_FALSE(ended("9", "3"));  // still borrowed, though not readable here
  EXPECT_TRUE(ended("9", "99"));
  EXPECT_FALSE(ended("8", "99"));  // a card that is no longer in Libby
  constexpr char NO_LIST[] = R"({"cards":[{"cardId":"9","advantageKey":"city"}]})";
  ASSERT_TRUE(LibbyClient::parseSync(NO_LIST, loans, holds, cards, coverage).ok());
  EXPECT_FALSE(ended("9", "99"));
}

TEST_F(LibbyTest, RejectsBadSync) {
  std::vector<Loan> loans;
  std::vector<Hold> holds;
  std::vector<std::pair<std::string, std::string>> cards;
  Coverage coverage;
  EXPECT_EQ(LibbyClient::parseSync("<html>", loans, holds, cards, coverage).error, Error::Reply);
  EXPECT_EQ(LibbyClient::parseSync(R"({"cards":[{"advantageKey":"x"}],"loans":[)", loans, holds, cards, coverage).error,
            Error::Reply);
  EXPECT_EQ(LibbyClient::parseSync(R"({"cards":[]})", loans, holds, cards, coverage).error, Error::NotLinked);
}

TEST_F(LibbyTest, AcceptLanguage) {
  // Lowercase letters backwards, the fifth and sixth.
  EXPECT_EQ(LibbyClient::acceptLanguage("", ""), "bh");
  EXPECT_EQ(LibbyClient::acceptLanguage("", "ab-C1"), "xx");
  EXPECT_EQ(LibbyClient::acceptLanguage("aZbcdefg", ""), "cb");
}

TEST_F(LibbyTest, MissingOrEmptySessionIsNotLinked) {
  EXPECT_EQ(client.load().error, Error::NotLinked);
  world.files.files[LIBBY_SESSION_PATH] = "{}";
  EXPECT_EQ(client.load().error, Error::NotLinked);
  world.files.unreadable.insert(LIBBY_SESSION_PATH);
  EXPECT_EQ(client.load().error, Error::Card);
}

TEST_F(LibbyTest, LinksWithoutLosingTheOldSession) {
  world.files.files[LIBBY_SESSION_PATH] = "old";
  http.on("/chip?", 200, R"({"identity":"anon","chip":"c1"})");
  http.on("/chip?", 200, R"({"identity":"full","chip":"c2"})");
  http.on("code?code=&", 200, R"({"code":"12345678"})");
  http.on("code?code=12345678", 200, R"({"result":"waiting"})");
  http.on("code?code=12345678", 200, R"({"result":"fulfilled","blessing":"b"})");
  http.on("/chip/clone", 200, "{}");
  http.on("/chip/sync", 200, SYNC);
  std::string code;
  ASSERT_TRUE(client.startLink(code).ok());
  EXPECT_EQ(code, "12345678");
  EXPECT_FALSE(header(http.requests[0], "Authorization"));
  EXPECT_FALSE(http.requests.back().repeatable);
  bool entered = true;
  ASSERT_TRUE(client.pollLink(code, entered).ok());
  EXPECT_FALSE(entered);
  EXPECT_TRUE(http.requests.back().repeatable);
  ASSERT_TRUE(client.pollLink(code, entered).ok());
  EXPECT_TRUE(entered);
  EXPECT_EQ(world.files.files[LIBBY_SESSION_PATH], "old");
  std::vector<Loan> loans;
  ASSERT_TRUE(client.finishLink(loans).ok());
  EXPECT_EQ(loans.size(), 3u);
  LibbyClient second(world.platform);
  EXPECT_TRUE(second.load().ok());
  EXPECT_NE(world.files.files[LIBBY_SESSION_PATH].find("\"full\""), std::string::npos);
}

TEST_F(LibbyTest, RenewsALapsedTokenOnce) {
  link();
  http.on("/chip?", 200, R"({"identity":"new","chip":"c"})");
  http.on("/chip/sync", 403, R"({"result":"missing_chip"})");
  http.on("/chip/sync", 200, SYNC);
  std::vector<Loan> loans;
  ASSERT_TRUE(client.sync(loans).ok());
  EXPECT_NE(http.requests[1].url.find("&v=abc"), std::string::npos);
  EXPECT_EQ(*header(http.requests[2], "Authorization"), "Bearer new");
  EXPECT_NE(world.files.files[LIBBY_SESSION_PATH].find("\"new\""), std::string::npos);

  http.routes.clear();
  http.requests.clear();
  http.on("/chip?", 200, R"({"identity":"new2","chip":"c"})");
  http.on("/chip/sync", 403, R"({"result":"missing_chip"})");
  EXPECT_EQ(client.sync(loans).error, Error::Server);
  EXPECT_EQ(http.count("/chip/sync"), 2u);
}

TEST_F(LibbyTest, RefusedRenewalNeedsLinking) {
  link();
  http.on("/chip/sync", 403, R"({"result":"missing_chip"})");
  http.on("/chip?", 403, R"({"result":"missing_chip"})");
  std::vector<Loan> loans;
  EXPECT_EQ(client.sync(loans).error, Error::NotLinked);
  EXPECT_EQ(http.count("/chip/sync"), 1u);
}

TEST_F(LibbyTest, RenewsBeforeTheTokenLapses) {
  const int64_t now = world.platform.nowMs() / 1000;
  ASSERT_GT(now, 0);
  const auto linkUntil = [&](const int64_t expires) {
    const std::string claims = R"({"chip":{"id":"abc-def"},"exp":)" + std::to_string(expires) + "}";
    const std::string token = "h." + base64(reinterpret_cast<const uint8_t*>(claims.data()), claims.size()) + ".s";
    world.files.files[LIBBY_SESSION_PATH] =
        R"({"identity":")" + token + R"(","chipId":"chip","cards":[{"name":"city","library":"City"}]})";
    http.routes.clear();
    http.requests.clear();
    http.on("/chip/sync", 200, SYNC);
    return client.load().ok();
  };
  std::vector<Loan> loans;
  ASSERT_TRUE(linkUntil(now + 6 * 86400));
  ASSERT_TRUE(client.sync(loans).ok());
  EXPECT_EQ(http.count("/chip?"), 0u);

  ASSERT_TRUE(linkUntil(now + 2 * 86400));
  http.on("/chip?", 200, R"({"identity":"new","chip":"c"})");
  ASSERT_TRUE(client.sync(loans).ok());
  EXPECT_EQ(*header(http.requests.back(), "Authorization"), "Bearer new");
  EXPECT_NE(world.files.files[LIBBY_SESSION_PATH].find("\"new\""), std::string::npos);

  // A failed early renewal does not stop the sync.
  ASSERT_TRUE(linkUntil(now + 2 * 86400));
  http.on("/chip?", 500, "{}");
  EXPECT_TRUE(client.sync(loans).ok());
  EXPECT_EQ(http.count("/chip?"), 1u);
}

TEST_F(LibbyTest, ErrorReplies) {
  link();
  std::vector<Loan> loans;
  http.on("/chip/sync", 400, R"({"result":"client_upgrade_required"})");
  EXPECT_EQ(client.sync(loans).error, Error::Outdated);
  http.routes.clear();
  http.on("/chip/sync", 500, R"({"result":"<b>https://secret</b>"})");
  EXPECT_EQ(client.sync(loans).code, "HTTP 500");
  http.routes.clear();
  http.on("/chip/sync", -1, "");
  EXPECT_EQ(client.sync(loans).error, Error::Network);
  world.cancel = true;
  EXPECT_EQ(client.sync(loans).error, Error::Cancelled);
}

TEST_F(LibbyTest, TokenStaysWithLibby) {
  link();
  Loan loan;
  loan.id = "1";
  loan.card = "9";
  loan.format = "ebook-epub-adobe";
  http.on("/fulfill/", 200, R"({"fulfill":{"href":"https://overdrive.com.evil.example/a.acsm"}})");
  http.on("a.acsm", 200, "<x/>");
  std::string acsm;
  ASSERT_TRUE(client.fetchAcsm(loan, acsm).ok());
  EXPECT_TRUE(header(http.requests[0], "Authorization"));
  EXPECT_FALSE(header(http.requests[1], "Authorization"));
  EXPECT_FALSE(http.requests[0].repeatable);
  EXPECT_FALSE(http.requests[1].repeatable);

  http.routes.clear();
  http.on("/fulfill/", 200, R"({"fulfill":{"href":"http://overdrive.com/a.acsm"}})");
  EXPECT_EQ(client.fetchAcsm(loan, acsm).error, Error::Reply);
}

}  // namespace
