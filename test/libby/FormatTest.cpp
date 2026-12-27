#include <gtest/gtest.h>

#include "Fakes.h"
#include "src/libby/License.h"

using namespace libby;

namespace {

TEST(Codec, Base64RoundTrip) {
  for (size_t size = 0; size < 6; size++) {
    const Bytes data(size, 0xFB);
    EXPECT_EQ(unbase64(base64(data)), data);
  }
  EXPECT_EQ(base64(reinterpret_cast<const uint8_t*>("foob"), 4), "Zm9vYg==");
  EXPECT_TRUE(unbase64("not base64!").empty());
}

TEST(Codec, Times) {
  int64_t t = 0;
  EXPECT_TRUE(parseTime("2026-12-26", t));
  EXPECT_EQ(t, 1798243200);
  EXPECT_TRUE(parseTime("2024-02-29T23:59:59.123Z", t));
  EXPECT_EQ(t, 1709251199);
  EXPECT_EQ(formatTime(t), "2024-02-29T23:59:59Z");
  EXPECT_TRUE(parseTime("2026-12-26T02:00:00+02:00", t));
  EXPECT_EQ(t, 1798243200);
  EXPECT_TRUE(parseTime("2026-12-25T19:00:00-0500", t));
  EXPECT_EQ(t, 1798243200);
  EXPECT_EQ(formatTime(4102444799), "2099-12-31T23:59:59Z");
  for (const char* bad : {"", "tomorrow", "2026-13-01", "2026-12-26T", "2026-12-26T10:00:00Zx", "26-12-2026"}) {
    EXPECT_FALSE(parseTime(bad, t)) << bad;
  }
}

TEST(Xml, CanonicalBytesMatchIndependentVector) {
  const auto root = xml::parse(vectors::DOCUMENT);
  ASSERT_TRUE(root);
  std::string bytes;
  ASSERT_TRUE(xml::canonicalize(*root, bytes));
  EXPECT_EQ(base64(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()), vectors::CANONICAL);
  // What is sent must hash the same as what was signed.
  const auto again = xml::parse(xml::serialize(*root));
  ASSERT_TRUE(again);
  std::string second;
  ASSERT_TRUE(xml::canonicalize(*again, second));
  EXPECT_EQ(second, bytes);
}

TEST(Xml, SignatureMatchesIndependentVector) {
  World world;
  AdeptClient adept(world.platform);
  auto root = xml::parse(vectors::DOCUMENT);
  ASSERT_TRUE(root);
  ASSERT_TRUE(adept.sign(World::activated(), *root));
  EXPECT_EQ(root->children.back().name, "adept:signature");
  EXPECT_EQ(root->children.back().content(), vectors::SIGNATURE);
}

TEST(Xml, RejectsHostileInput) {
  EXPECT_FALSE(xml::parse(""));
  EXPECT_FALSE(xml::parse("<a><b></a>"));
  EXPECT_FALSE(xml::parse("<a/><b/>"));
  EXPECT_FALSE(xml::parse("<!DOCTYPE a [<!ENTITY x \"y\">]><a>&x;</a>"));
  EXPECT_FALSE(xml::parse("<!DOCTYPE a SYSTEM \"http://example.com/a.dtd\"><a/>"));
  EXPECT_FALSE(xml::parse("<a>" + std::string(xml::MAX_BYTES, 'x') + "</a>"));
  std::string deep, wide = "<a>", attributes = "<a";
  for (size_t i = 0; i <= xml::MAX_DEPTH; i++) deep += "<d>";
  for (size_t i = 0; i <= xml::MAX_DEPTH; i++) deep += "</d>";
  for (size_t i = 0; i <= xml::MAX_NODES; i++) wide += "<b/>";
  for (int i = 0; i < 40; i++) attributes += " a" + std::to_string(i) + "=\"1\"";
  EXPECT_FALSE(xml::parse(deep));
  EXPECT_FALSE(xml::parse(wide + "</a>"));
  EXPECT_FALSE(xml::parse(attributes + "/>"));
}

TEST(Xml, CanonicalRejectsLongStrings) {
  std::string out;
  EXPECT_FALSE(xml::canonicalize(xml::Node("a", std::string(0x10000, 'x')), out));
}

TEST(Xml, ErrorReplyIsNotAnElementWithTheSameEnding) {
  const auto root = xml::parse("<adept:error xmlns:adept=\"x\" data=\"E_X http://a\"/>");
  ASSERT_TRUE(root);
  EXPECT_TRUE(xml::isNamed(*root, "error"));
  EXPECT_FALSE(xml::isNamed(*root, "rror"));
}

struct License : testing::Test {
  OpensslCrypto crypto;
  uint8_t key[16] = {};
  Status open(const std::string& rights, const std::string& user = vectors::USER) {
    const auto root = xml::parse(rights);
    return root ? contentKey(*root, user, unbase64(vectors::LICENSE_KEY), crypto, key) : Status(Error::Reply);
  }
};

TEST_F(License, KeyFromEveryLayout) {
  for (const char* rights :
       {vectors::RIGHTS_PLAIN, vectors::RIGHTS_TYPED, vectors::RIGHTS_NEGATIVE, vectors::RIGHTS_UNNUMBERED}) {
    memset(key, 0, sizeof(key));
    ASSERT_TRUE(open(rights).ok());
    EXPECT_EQ(base64(key, sizeof(key)), vectors::BOOK_KEY);
  }
}

TEST_F(License, RefusesOtherAccountAndDamage) {
  EXPECT_EQ(open(vectors::RIGHTS_PLAIN, "urn:uuid:other").error, Error::WrongAccount);
  std::string rights = vectors::RIGHTS_PLAIN;
  const size_t at = rights.find("<encryptedKey>") + 20;
  rights[at] = rights[at] == 'A' ? 'B' : 'A';
  EXPECT_EQ(open(rights).error, Error::License);
  rights = vectors::RIGHTS_TYPED;
  rights.replace(rights.find("<voucher>"), 20, "<voucher>zz");
  EXPECT_FALSE(open(rights).ok());
  EXPECT_EQ(open("<rights/>").error, Error::License);
}

int64_t expiry(const std::string& body) { return licenseExpiry(*xml::parse("<rights>" + body + "</rights>")); }

TEST_F(License, Expiry) {
  EXPECT_EQ(licenseExpiry(*xml::parse(vectors::RIGHTS_PLAIN)), 1893553445);
  EXPECT_EQ(expiry("<date>2026-12-26T00:00:00Z</date><display><duration>86400</duration></display>"), 1798329600);
  // `until` wins; an unreadable one falls back to the duration.
  EXPECT_EQ(expiry("<date>2026-12-26</date><display><until>2027-01-01</until><duration>1</duration></display>"),
            1798761600);
  EXPECT_EQ(expiry("<date>2026-12-26</date><display><until>soon</until><duration>60</duration></display>"), 1798243260);
  EXPECT_EQ(expiry("<print><until>2027-01-01</until></print>"), 0);
  EXPECT_EQ(expiry("<display/>"), 0);
}

}  // namespace
