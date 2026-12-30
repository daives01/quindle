#include <gtest/gtest.h>

#include "Fakes.h"

using namespace libby;

namespace {

constexpr char CHECKPOINT[] = "/.crosspoint/content-activation.json";
constexpr char CREDENTIAL[] = "/.crosspoint/content.key";
constexpr char DEVICE[] = "device-id";
constexpr char USER[] = "reader@example.com";
constexpr char REFUSED[] = R"(<error xmlns="http://ns.adobe.com/adept" data="E_ACT_TOO_MANY https://x/secret"/>)";
constexpr char TOKEN[] =
    R"(<activationToken xmlns="http://ns.adobe.com/adept"><device>urn:uuid:new</device></activationToken>)";

struct AdeptTest : testing::Test {
  World world;
  FakeFiles& files = world.files;
  FakeHttp& http = world.http;
  AdeptClient adept{world.platform};
  AccountStore store{files, ""};
  std::string seenPassword;

  void serviceInfo() {
    const std::string certificate = std::string("<certificate>") + vectors::SERVICE_CERT + "</certificate>";
    http.on("/ActivationServiceInfo", 200,
            "<info xmlns=\"http://ns.adobe.com/adept\"><authURL>http://auth.test/adept</authURL>"
            "<userInfoURL>https://user.test</userInfoURL>" +
                certificate + "</info>");
    http.on("/AuthenticationServiceInfo", 200, "<info>" + certificate + "</info>");
    http.on("/SignInDirect", 200, "");
    http.onSend = [this](const Request& request) {
      if (request.url.find("/SignInDirect") == std::string::npos) return;
      for (auto& route : http.routes) {
        if (route.match == "/SignInDirect") route.reply.body = credentials(request.body);
      }
    };
  }

  // Answers a sign-in as the service does: opens the sealed login, then sends
  // keys that only the reader's salt opens.
  std::string credentials(const std::string& body) {
    const auto root = xml::parse(body);
    const Bytes sealed = unbase64(xml::find(*root, "signInData")->content());
    const Bytes service = unbase64(vectors::SERVICE_KEY);
    uint8_t plain[128];
    EXPECT_EQ(world.crypto.rsaPrivateRaw(service.data(), service.size(), sealed.data(), sealed.size(), plain, 128),
              128);
    size_t at = 2;
    while (plain[at]) at++;
    const uint8_t* salt = plain + at + 1;
    const uint8_t* user = salt + 16;
    const uint8_t* password = user + 1 + user[0];
    seenPassword.assign(reinterpret_cast<const char*>(password) + 1, password[0]);

    Bytes key = unbase64(vectors::LICENSE_KEY);
    Bytes wrapped(16 + (key.size() / 16 + 1) * 16);
    world.crypto.aes128CbcEncrypt(salt, wrapped.data(), key.data(), key.size(), wrapped.data() + 16);

    const Bytes signing = unbase64(vectors::SIGNING_KEY), certificate = unbase64(vectors::SIGNING_CERT);
    const uint8_t* keyAt = signing.data();
    const uint8_t* certificateAt = certificate.data();
    EVP_PKEY* pkey = d2i_AutoPrivateKey(nullptr, &keyAt, static_cast<long>(signing.size()));
    X509* x509 = d2i_X509(nullptr, &certificateAt, static_cast<long>(certificate.size()));
    PKCS12* p12 = PKCS12_create(base64(salt, 16).c_str(), "test", pkey, x509, nullptr, 0, 0, 0, 0, 0);
    Bytes bundle(static_cast<size_t>(i2d_PKCS12(p12, nullptr)));
    uint8_t* to = bundle.data();
    i2d_PKCS12(p12, &to);
    PKCS12_free(p12);
    X509_free(x509);
    EVP_PKEY_free(pkey);
    return std::string("<credentials xmlns=\"http://ns.adobe.com/adept\"><user>") + vectors::USER + "</user><pkcs12>" +
           base64(bundle) + "</pkcs12><licenseCertificate>bGlj</licenseCertificate><encryptedPrivateLicenseKey>" +
           base64(wrapped) + "</encryptedPrivateLicenseKey></credentials>";
  }

  Status activate(bool retry = false, const char* user = USER, const char* device = DEVICE) {
    return adept.activate(store, device, user, "p\xC3\xA4ss", retry);
  }
};

TEST_F(AdeptTest, ActivatesAndSaves) {
  serviceInfo();
  http.on("/Activate", 200, TOKEN);
  ASSERT_TRUE(activate().ok());
  EXPECT_EQ(seenPassword, "p\xC3\xA4ss");
  EXPECT_EQ(http.requests[1].url, "https://auth.test/adept/AuthenticationServiceInfo");
  EXPECT_EQ(http.count("/Activate"), 1u);

  AccountStore again(files, "");
  ASSERT_EQ(again.load(), AccountState::Ready);
  EXPECT_EQ(again.account().deviceUuid, "urn:uuid:new");
  EXPECT_EQ(again.account().privateLicenseKey, vectors::LICENSE_KEY);
  EXPECT_EQ(again.account().signingKey, vectors::SIGNING_KEY);
  for (const auto& [path, data] : files.files) EXPECT_EQ(data.find("p\xC3\xA4ss"), std::string::npos) << path;

  // The request is signed over everything except the signature itself.
  auto request = xml::parse(http.requests.back().body);
  std::string signature;
  ASSERT_TRUE(xml::take(*request, "signature", signature));
  ASSERT_TRUE(adept.sign(again.account(), *request));
  EXPECT_EQ(request->children.back().content(), signature);
  // The nonce is the time plus fixed offsets; the request lives ten minutes.
  const Bytes nonce = unbase64(xml::find(*request, "nonce")->content());
  ASSERT_EQ(nonce.size(), 12u);
  EXPECT_EQ(nonce[0], static_cast<uint8_t>(world.now));
  EXPECT_EQ(xml::find(*request, "expiration")->content(), "2026-12-26T00:10:00Z");

  EXPECT_TRUE(activate().ok());
  EXPECT_EQ(http.count("/Activate"), 1u);
}

TEST_F(AdeptTest, CheckpointIsOnTheCardBeforeTheRequest) {
  serviceInfo();
  http.on("/Activate", 200, TOKEN);
  auto answer = http.onSend;
  bool requested = false;
  http.onSend = [&](const Request& request) {
    answer(request);
    if (request.url.find("/Activate") == std::string::npos || request.url.find("Info") != std::string::npos) return;
    requested = files.files[CHECKPOINT].find("\"requested\"") != std::string::npos;
    EXPECT_FALSE(request.followRedirects);
  };
  ASSERT_TRUE(activate().ok());
  EXPECT_TRUE(requested);
}

TEST_F(AdeptTest, LostReplyNeverActivatesTwice) {
  serviceInfo();
  http.on("/Activate", -1, "");
  EXPECT_EQ(activate().error, Error::Pending);
  EXPECT_EQ(http.count("adept/Activate"), 1u);
  const std::string saved = files.files[CHECKPOINT];

  // A restart, another press and another account all leave it alone.
  AccountStore restarted(files, "");
  EXPECT_EQ(restarted.load(), AccountState::Pending);
  EXPECT_EQ(activate().error, Error::Pending);
  EXPECT_EQ(activate(true, "other@example.com").error, Error::PendingOther);
  EXPECT_EQ(activate(true, USER, "another reader").error, Error::Damaged);
  EXPECT_EQ(files.files[CHECKPOINT], saved);
  EXPECT_EQ(http.count("adept/Activate"), 1u);

  // The confirmed retry sends the same identity without signing in again.
  const size_t signIns = http.count("/SignInDirect");
  http.routes.clear();
  http.on("/Activate", 200, TOKEN);
  const std::string fingerprint = store.checkpoint()->session.fingerprint;
  ASSERT_TRUE(activate(true, " Reader@Example.com ").ok());
  EXPECT_EQ(http.count("/SignInDirect"), signIns);
  EXPECT_NE(http.requests.back().body.find(fingerprint), std::string::npos);
  EXPECT_EQ(store.load(), AccountState::Ready);
}

TEST_F(AdeptTest, UnclearRepliesStayPending) {
  for (const auto& [status, body] :
       std::vector<std::pair<int, std::string>>{{500, "<html/>"}, {200, "garbage"}, {200, "<token/>"}, {302, ""}}) {
    files.files.clear();
    http.routes.clear();
    serviceInfo();
    http.on("/Activate", status, body);
    EXPECT_EQ(activate().error, Error::Pending) << status << body;
    EXPECT_EQ(store.load(), AccountState::Pending);
  }
}

TEST_F(AdeptTest, RefusalAllowsAnotherTry) {
  serviceInfo();
  http.on("/Activate", 200, REFUSED);
  const Status status = activate();
  EXPECT_EQ(status.error, Error::Server);
  EXPECT_EQ(status.code, "E_ACT_TOO_MANY");
  EXPECT_EQ(files.files[CHECKPOINT].find("secret"), std::string::npos);
  EXPECT_EQ(store.load(), AccountState::Missing);
  const std::string serial = store.checkpoint()->session.serial;
  const std::string salt = store.checkpoint()->session.salt;
  http.routes.clear();
  serviceInfo();
  http.on("/Activate", 200, TOKEN);
  ASSERT_TRUE(activate().ok());
  EXPECT_EQ(store.account().serial, serial);
  EXPECT_EQ(store.account().salt, salt);
}

TEST_F(AdeptTest, NothingIsSentWithoutACheckpoint) {
  serviceInfo();
  http.on("/Activate", 200, TOKEN);
  auto answer = http.onSend;
  http.onSend = [&](const Request& request) {
    answer(request);
    if (request.url.find("/SignInDirect") != std::string::npos) files.unwritable.insert(CHECKPOINT);
  };
  EXPECT_EQ(activate().error, Error::Card);
  EXPECT_EQ(http.count("adept/Activate"), 0u);
}

TEST_F(AdeptTest, NoConnectionIsNotPending) {
  serviceInfo();
  http.routes.push_back({"/Activate", {}, false});
  EXPECT_EQ(activate().error, Error::Network);
  EXPECT_EQ(store.load(), AccountState::Missing);
}

TEST_F(AdeptTest, WrongPasswordNeverReachesActivation) {
  serviceInfo();
  http.onSend = nullptr;
  for (auto& route : http.routes) {
    if (route.match == "/SignInDirect") route.reply.body = R"(<error data="E_AUTH_FAILED reader"/>)";
  }
  const Status status = activate();
  EXPECT_EQ(status.code, "E_AUTH_FAILED");
  EXPECT_EQ(http.count("adept/Activate"), 0u);
}

TEST_F(AdeptTest, CredentialLostAfterActivationIsRebuilt) {
  serviceInfo();
  http.on("/Activate", 200, TOKEN);
  files.unwritable.insert(CREDENTIAL);
  ASSERT_TRUE(activate().ok());
  EXPECT_FALSE(files.exists(CREDENTIAL));
  files.unwritable.clear();
  EXPECT_EQ(store.load(), AccountState::Ready);
  EXPECT_TRUE(files.exists(CREDENTIAL));
  EXPECT_EQ(http.count("adept/Activate"), 1u);
}

TEST_F(AdeptTest, DamagedFilesAreNotReplaced) {
  files.files[CHECKPOINT] = "{\"version\":1,";
  EXPECT_EQ(activate().error, Error::Damaged);
  files.files.clear();
  files.unreadable.insert(CREDENTIAL);
  EXPECT_EQ(activate().error, Error::Damaged);
  files.unreadable.clear();
  files.files[CREDENTIAL] = "FREEINK-CONTENT-KEY 1\nprotectedContentState: e30=\n";
  EXPECT_EQ(activate().error, Error::Damaged);
  files.files[CREDENTIAL] = "FREEINK-CONTENT-KEY 1\nserial: abc\n";
  EXPECT_EQ(activate().error, Error::Damaged);
  EXPECT_TRUE(http.requests.empty());
}

TEST_F(AdeptTest, NeedsAClock) {
  world.now = 0;
  EXPECT_EQ(activate().error, Error::Clock);
  EXPECT_TRUE(http.requests.empty());
}

TEST(Credential, BothLayouts) {
  const Account account = World::activated();
  Account read;
  const std::string text = AccountStore::formatCredential(account);
  ASSERT_TRUE(AccountStore::parseCredential(text, read));
  EXPECT_EQ(read.deviceUuid, account.deviceUuid);
  EXPECT_EQ(read.clientOS, "Linux");

  std::string old =
      "FREEINK-CONTENT-KEY 1\r\nusername: u\r\nuserUuid: urn:uuid:u\r\ndeviceUuid: urn:uuid:d\r\n"
      "serial: s\r\nfingerprint: f==\r\nprivateLicenseKey: AAAA\r\ndevicesalt: AAAA\r\n";
  EXPECT_FALSE(AccountStore::parseCredential(old, read));
  old += "signingKeyPkcs8: BBBB\r\nsigningCertDer: CCCC\r\nauthenticationCertificate: DDDD\r\n";
  ASSERT_TRUE(AccountStore::parseCredential(old, read));
  EXPECT_EQ(read.fingerprint, "f==");
  EXPECT_EQ(read.signingKey, "BBBB");
  EXPECT_EQ(read.authenticationCertificate, "DDDD");
  EXPECT_EQ(read.activationUrl, ADEPT_SERVICE);
  EXPECT_FALSE(AccountStore::parseCredential("PASSWORD 1\n", read));
}

TEST(Credential, FoundInThePluginFolderFirst) {
  FakeFiles files;
  Account account = World::activated();
  files.files[CREDENTIAL] = AccountStore::formatCredential(account);
  account.deviceUuid = "urn:uuid:plugin";
  files.files["/plugins/protected-content/content.key"] = AccountStore::formatCredential(account);
  AccountStore store(files, "/plugins/protected-content");
  ASSERT_EQ(store.load(), AccountState::Ready);
  EXPECT_EQ(store.account().deviceUuid, "urn:uuid:plugin");
}

// The Libby plugin's checkpoints and the older id name.
TEST(Credential, ReadsPluginCheckpoints) {
  Checkpoint checkpoint;
  EXPECT_TRUE(AccountStore::parseCheckpoint(
      R"({"version":1,"hardwareMac":"aa:bb","account":"u","phase":"identity",
          "session":{"salt":"AAAA","device":{"serial":"s","fingerprint":"f"},"act":null}})",
      checkpoint));
  EXPECT_EQ(checkpoint.deviceId, "aa:bb");
  EXPECT_FALSE(AccountStore::parseCheckpoint(
      R"({"version":1,"deviceId":"d","account":"u","phase":"requested",
          "session":{"salt":"AAAA","device":{"serial":"s","fingerprint":"f"},"act":null}})",
      checkpoint));
}

// ---- Fulfilment and downloads ----

constexpr char ACSM[] = R"(<?xml version="1.0"?>
<fulfillmentToken fulfillmentType="loan" xmlns="http://ns.adobe.com/adept">
  <distributor>urn:uuid:x</distributor><operatorURL>https://operator.test/fulfillment/</operatorURL>
  <resourceItemInfo><metadata><dc:title xmlns:dc="http://purl.org/dc/elements/1.1/">T</dc:title></metadata>
  </resourceItemInfo><hmac>aG1hYw==</hmac></fulfillmentToken>)";

std::string fulfillment(std::string until = "2030-01-02T03:04:05Z") {
  std::string license = vectors::RIGHTS_TYPED;
  const size_t from = license.find("<licenseToken");
  license = license.substr(from, license.find("</adept:rights>") - from);
  license.replace(license.find("2030-01-02T03:04:05Z"), 20, until);
  return "<envelope xmlns=\"http://ns.adobe.com/adept\"><fulfillmentResult><resourceItemInfo>"
         "<src>http://files.test/book?sig=secret</src>" +
         license +
         "</resourceItemInfo></fulfillmentResult><notify><notifyURL>https://operator.test/notify</notifyURL>"
         "<body><x>1</x></body></notify></envelope>";
}

struct ShelfTest : AdeptTest {
  LibbyClient client{world.platform};
  Shelf shelf{world.platform, "/Books"};
  Account account = World::activated();

  void SetUp() override {
    files.files[LIBBY_SESSION_PATH] = R"({"identity":"a.b.c","chipId":"c","cards":[{"name":"n","library":"l"}]})";
    ASSERT_TRUE(client.load().ok());
    Loan loan;
    loan.id = "1";
    loan.card = "9";
    loan.title = "A: Book";
    loan.format = "ebook-epub-adobe";
    loan.due = 1893553445;
    ASSERT_TRUE(shelf.update({loan}));
    http.on("/fulfill/", 200, R"({"fulfill":{"href":"https://fulfill.overdrive.com/a.acsm"}})");
    http.on("a.acsm", 200, ACSM);
    http.on("/Auth", 200, "<success/>");
    http.on("/InitLicenseService", 200, "<success/>");
    http.on("/LicenseServiceInfo", 200, "<info><certificate>Y2VydA==</certificate></info>");
    http.on("/notify", 500, "");
  }
  void refuseOnce(const char* code) {
    http.on("/Fulfill", 200, std::string("<error data=\"") + code + "\"/>");
    http.on("/Fulfill", 200, fulfillment());
  }
  Status download() { return shelf.download(0, client, adept, &account); }
};

TEST_F(ShelfTest, SavesOnlyTheEncryptedBookItsLicenseAndWrappedKey) {
  http.on("/Fulfill", 200, fulfillment());
  ASSERT_TRUE(download().ok());
  EXPECT_EQ(shelf.loans()[0].path, "/Books/A_ Book.epub");
  EXPECT_EQ(files.lastKey, vectors::BOOK_KEY);
  EXPECT_EQ(files.keys["/Books/A_ Book.epub"], 1893553445);
  EXPECT_TRUE(shelf.onReader(shelf.loans()[0]));
  EXPECT_FALSE(files.exists("/Books/A_ Book.epub.part"));
  for (const auto& [path, data] : files.files) {
    EXPECT_EQ(data.find(vectors::BOOK_KEY), std::string::npos) << path;
    EXPECT_EQ(data.find("sig=secret"), std::string::npos) << path;
  }
  // A saved licence opens the book again.
  uint8_t key[16];
  int64_t expires = 0;
  ASSERT_TRUE(adept.openRights(account, files.files["/Books/A_ Book.epub.rights"], key, expires).ok());
  EXPECT_EQ(base64(key, 16), vectors::BOOK_KEY);

  // The signature covers the request without the distributor's hmac.
  for (const Request& sent : http.requests) {
    if (sent.url != "https://operator.test/fulfillment/Fulfill") continue;
    auto request = xml::parse(sent.body);
    std::string signature, hmac;
    ASSERT_TRUE(xml::take(*request, "signature", signature));
    ASSERT_TRUE(xml::take(*request, "hmac", hmac));
    EXPECT_EQ(hmac, "aG1hYw==");
    ASSERT_TRUE(adept.sign(account, *request));
    EXPECT_EQ(request->children.back().content(), signature);
  }

  Shelf restarted(world.platform, "/Books");
  ASSERT_TRUE(restarted.load());
  EXPECT_TRUE(restarted.onReader(restarted.loans()[0]));
}

std::string acsmFor(const char* title) {
  std::string acsm = ACSM;
  return acsm.replace(acsm.find(">T<") + 1, 1, title);
}

TEST_F(ShelfTest, AddsAnAcsmFile) {
  http.on("/Fulfill", 200, fulfillment());
  files.files["/Books/x.acsm"] = ACSM;
  ASSERT_TRUE(shelf.add("/Books/x.acsm", adept, account).ok());
  EXPECT_EQ(files.keys["/Books/T.epub"], 1893553445);
  EXPECT_TRUE(files.exists("/Books/T.epub.rights"));
  EXPECT_FALSE(files.exists("/Books/x.acsm"));
  EXPECT_TRUE(shelf.loans()[0].path.empty());
}

TEST_F(ShelfTest, DownloadPrefersAFileOnTheCard) {
  http.on("/Fulfill", 200, fulfillment());
  files.files["/Books/other.acsm"] = acsmFor("A: Bookshop");
  files.files["/URLLink.acsm"] = acsmFor("a: book: A Novel");
  ASSERT_TRUE(download().ok());
  EXPECT_EQ(http.count("/fulfill/"), 0u);  // Libby is not asked
  EXPECT_FALSE(files.exists("/URLLink.acsm"));
  EXPECT_TRUE(files.exists("/Books/other.acsm"));
  Shelf restarted(world.platform, "/Books");
  ASSERT_TRUE(restarted.load());
  EXPECT_EQ(restarted.loans()[0].path, "/Books/A_ Book.epub");
  EXPECT_TRUE(restarted.onReader(restarted.loans()[0]));
}

TEST_F(ShelfTest, RefusedFilesStayAndANewerOneWorks) {
  http.on("/Fulfill", 200, "<error data=\"E_ADEPT_REQUEST_EXPIRED\"/>");
  http.on("/Fulfill", 200, "<error data=\"E_ADEPT_REQUEST_EXPIRED\"/>");
  http.on("/Fulfill", 200, fulfillment());
  files.files["/Books/1.acsm"] = acsmFor("A: Book");
  EXPECT_EQ(download().code, "E_ADEPT_REQUEST_EXPIRED");
  EXPECT_EQ(http.count("/fulfill/"), 0u);
  EXPECT_TRUE(files.exists("/Books/1.acsm"));
  files.files["/Books/2.acsm"] = acsmFor("A: Book");
  EXPECT_TRUE(download().ok());
  EXPECT_FALSE(files.exists("/Books/2.acsm"));
}

TEST_F(ShelfTest, RefusesUnusableFiles) {
  http.on("/Fulfill", 200, fulfillment("2026-12-25T00:00:00Z"));
  files.files["/a.acsm"] = "<html/>";
  files.files["/b.acsm"] = ACSM;
  const auto before = files.files;
  EXPECT_EQ(shelf.add("/a.acsm", adept, account).error, Error::Reply);
  EXPECT_TRUE(http.requests.empty());
  EXPECT_EQ(shelf.add("/b.acsm", adept, account).error, Error::Expired);
  EXPECT_TRUE(http.downloads.empty());
  EXPECT_EQ(files.files, before);
}

TEST_F(ShelfTest, FulfillmentCacheSurvivesRestartAndFailedWritesKeepActivation) {
  files.files[CREDENTIAL] = AccountStore::formatCredential(account);
  AccountStore saved(files, "");
  ASSERT_EQ(saved.load(), AccountState::Ready);
  http.on("/Fulfill", 200, fulfillment());
  ASSERT_TRUE(shelf.download(0, client, adept, &saved.account()).ok());
  files.unwritable.insert(CREDENTIAL);
  EXPECT_FALSE(saved.saveCaches());
  AccountStore reopened(files, "");
  ASSERT_EQ(reopened.load(), AccountState::Ready);
  files.unwritable.clear();
  ASSERT_TRUE(saved.saveCaches());
  ASSERT_EQ(reopened.load(), AccountState::Ready);
  ASSERT_TRUE(shelf.download(0, client, adept, &reopened.account()).ok());
  EXPECT_EQ(http.count("/Auth"), 1u);
  EXPECT_EQ(http.count("/LicenseServiceInfo"), 1u);
  files.unwritable.insert(CREDENTIAL);
  EXPECT_TRUE(reopened.saveCaches());
}

TEST_F(ShelfTest, KeepsHoldsAcrossARestart) {
  ASSERT_TRUE(shelf.update({}, {{"Waiting", "B. Writer", 14, false}, {"Here", "", -1, true}}));
  Shelf restarted(world.platform, "/Books");
  ASSERT_TRUE(restarted.load());
  ASSERT_EQ(restarted.holds().size(), 2u);
  EXPECT_EQ(restarted.holds()[0].waitDays, 14);
  EXPECT_TRUE(restarted.holds()[1].ready);
}

TEST_F(ShelfTest, SignsInToTheDistributorAgainOnce) {
  refuseOnce("E_ADEPT_DISTRIBUTOR_AUTH https://x");
  ASSERT_TRUE(download().ok());
  EXPECT_EQ(http.count("/Auth"), 2u);
}

TEST_F(ShelfTest, ReportsRefusals) {
  refuseOnce("E_LIC_ALREADY_FULFILLED_BY_ANOTHER_USER https://x");
  const Status status = download();
  EXPECT_EQ(status.error, Error::Server);
  EXPECT_EQ(status.code, "E_LIC_ALREADY_FULFILLED_BY_ANOTHER_USER");
  EXPECT_TRUE(http.downloads.empty());
}

TEST_F(ShelfTest, FailedDownloadsLeaveNothing) {
  http.on("/Fulfill", 200, fulfillment());
  const auto before = files.files;
  http.downloadResult = Error::Network;  // truncated
  EXPECT_EQ(download().error, Error::Network);
  EXPECT_EQ(files.files, before);
  http.downloadResult = Error::Cancelled;
  EXPECT_EQ(download().error, Error::Cancelled);
  EXPECT_EQ(files.files, before);
  http.downloadResult = {};
  http.downloadBody = "<html>";
  EXPECT_EQ(download().error, Error::Reply);
  EXPECT_EQ(files.files, before);
  http.downloadBody = "PK";
  files.unwritable.insert("/Books/A_ Book.epub.key");
  EXPECT_EQ(download().error, Error::Card);
  EXPECT_EQ(files.files, before);
}

TEST_F(ShelfTest, ExpiredLoansAreNotDownloaded) {
  http.on("/Fulfill", 200, fulfillment("2026-12-25T00:00:00Z"));
  EXPECT_EQ(download().error, Error::Expired);
  EXPECT_TRUE(http.downloads.empty());
}

TEST_F(ShelfTest, NeedsAnAccountUnlessTheFormatIsOpen) {
  EXPECT_EQ(shelf.download(0, client, adept, nullptr).error, Error::NotActivated);
  Loan open = shelf.loans()[0];
  open.id = "2";
  open.format = "ebook-epub-open";
  ASSERT_TRUE(shelf.update({open}));
  ASSERT_TRUE(shelf.download(0, client, adept, nullptr).ok());
  EXPECT_FALSE(files.exists(shelf.loans()[0].path + ".rights"));
  EXPECT_TRUE(shelf.onReader(shelf.loans()[0]));
}

TEST_F(ShelfTest, RenewalPreservesThePreviousBookUntilShelfCommit) {
  http.on("/Fulfill", 200, fulfillment());
  ASSERT_TRUE(download().ok());
  Loan renewed = shelf.loans()[0];
  const std::string path = renewed.path;
  renewed.path.clear();
  renewed.due += 14 * 86400;
  ASSERT_TRUE(shelf.update({renewed}));
  EXPECT_EQ(shelf.loans()[0].path, path);
  EXPECT_FALSE(shelf.onReader(shelf.loans()[0]));
  const auto before = files.files;
  files.unwritable.insert("/.crosspoint/libby-loans.json");
  EXPECT_EQ(download().error, Error::Card);
  EXPECT_EQ(shelf.loans()[0].path, path);
  EXPECT_EQ(files.files, before);
  files.unwritable.clear();
  ASSERT_TRUE(download().ok());
  EXPECT_NE(shelf.loans()[0].path, path);
  ASSERT_TRUE(shelf.load());
  EXPECT_NE(shelf.loans()[0].path, path);
}

TEST_F(ShelfTest, OversizedRefreshKeepsTheReadableShelf) {
  EXPECT_FALSE(shelf.update({}, std::vector<Hold>(256, {std::string(1024, 'x'), "", 0, false})));
  EXPECT_EQ(shelf.loans().size(), 1u);
  ASSERT_TRUE(shelf.load());
  EXPECT_EQ(shelf.loans().size(), 1u);
}

TEST_F(ShelfTest, ReturnedLoanLocksItsBook) {
  http.on("/Fulfill", 200, fulfillment());
  ASSERT_TRUE(download().ok());
  const std::string path = shelf.loans()[0].path;
  Coverage coverage;
  ASSERT_TRUE(Shelf(shelf).update({}, {}, coverage));
  EXPECT_EQ(files.keys[path], 1893553445);  // not known to have ended

  coverage.cards = {"9"};
  files.unwritable.insert(path + ".key");
  EXPECT_FALSE(shelf.update({}, {}, coverage));
  ASSERT_EQ(shelf.loans().size(), 1u);  // so the next refresh tries again
  files.unwritable.clear();
  ASSERT_TRUE(shelf.update({}, {}, coverage));
  EXPECT_EQ(files.keys[path], 1);
  EXPECT_EQ(files.lastKey, "AAAAAAAAAAAAAAAAAAAAAA==");
  EXPECT_FALSE(files.exists(path + ".rights"));
  EXPECT_TRUE(files.exists(path));
}

TEST_F(ShelfTest, NeverOverwritesAnotherBook) {
  files.files["/Books/A_ Book.epub"] = "mine";
  http.on("/Fulfill", 200, fulfillment());
  ASSERT_TRUE(download().ok());
  EXPECT_EQ(shelf.loans()[0].path, "/Books/A_ Book (2).epub");
  EXPECT_EQ(files.files["/Books/A_ Book.epub"], "mine");
}

TEST_F(ShelfTest, FindsBooksThePluginSaved) {
  files.files["/Libby/A_ Book.epub"] = "PK";
  files.files["/Libby/A_ Book.epub.rights"] = vectors::RIGHTS_PLAIN;
  shelf.adopt(nullptr, adept);
  EXPECT_FALSE(shelf.onReader(shelf.loans()[0]));
  shelf.adopt(&account, adept);
  EXPECT_TRUE(shelf.onReader(shelf.loans()[0]));
  EXPECT_EQ(files.lastKey, vectors::BOOK_KEY);
  world.now = 1900000000000;
  EXPECT_FALSE(shelf.onReader(shelf.loans()[0]));
}

}  // namespace
