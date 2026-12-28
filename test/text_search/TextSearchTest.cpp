#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "TextSearch.h"

namespace {

std::vector<TextSearch::Match> search(const std::string& query, const std::string& xhtml, const size_t chunk = 7,
                                      const size_t limit = 100, bool* wellFormed = nullptr) {
  std::vector<TextSearch::Match> matches;
  TextSearch finder(query, [&](TextSearch::Match&& match) {
    matches.push_back(std::move(match));
    return matches.size() < limit;
  });
  if (!finder.ready()) return matches;
  for (size_t at = 0; at < xhtml.size(); at += chunk) {
    const size_t size = std::min(chunk, xhtml.size() - at);
    if (finder.write(reinterpret_cast<const uint8_t*>(xhtml.data()) + at, size) != size) break;
  }
  const bool ok = finder.finish();
  if (wellFormed) *wellFormed = ok;
  return matches;
}

std::vector<TextSearch::Match> searchBody(const std::string& query, const std::string& body) {
  return search(query, "<!DOCTYPE html SYSTEM \"xhtml11.dtd\"><html><head><title>Whale</title></head><body>" + body +
                           "</body></html>");
}

}  // namespace

TEST(TextSearch, CountsVisibleCodepoints) {
  const auto matches = searchBody("whale", "<p>Caf\xC3\xA9 whale</p><script>whale</script><p>A Whale</p>");
  ASSERT_EQ(matches.size(), 2u);
  EXPECT_EQ(matches[0].start, 5u);
  EXPECT_EQ(matches[0].end, 10u);
  EXPECT_EQ(matches[1].start, 12u);
}

TEST(TextSearch, IgnoresAccentsQuotesDashesAndSoftHyphens) {
  EXPECT_EQ(searchBody("cafe", "<p>CAF\xC3\x89</p>").size(), 1u);
  EXPECT_EQ(searchBody("cafe", "<p>cafe\xCC\x81</p>").size(), 1u);
  EXPECT_EQ(searchBody("caf\xC3\xA9", "<p>cafe</p>").size(), 1u);
  EXPECT_EQ(searchBody("don't", "<p>don\xE2\x80\x99t</p>").size(), 1u);
  EXPECT_EQ(searchBody("well-known", "<p>well\xE2\x80\x91known</p>").size(), 1u);
  EXPECT_EQ(searchBody("aesop", "<p>\xC3\x86sop</p>").size(), 1u);
  const auto matches = searchBody("extraordinary", "<p>extra\xC2\xADordinary</p>");
  ASSERT_EQ(matches.size(), 1u);
  EXPECT_EQ(matches[0].end, 14u);
  EXPECT_EQ(matches[0].snippet, "extraordinary");
}

TEST(TextSearch, MatchesAcrossInlineTagsAndLines) {
  EXPECT_EQ(searchBody("Moby Dick", "<p>Mo<b>by</b>\n   <i>Di</i>ck</p>").size(), 1u);
  EXPECT_EQ(searchBody("  moby   dick ", "<p>moby&#160;dick</p>").size(), 1u);
  EXPECT_EQ(searchBody("moby dick", "<p>moby&nbsp;dick</p>").size(), 1u);
  // Words in different paragraphs are not one word.
  EXPECT_TRUE(searchBody("mobydick", "<p>moby</p><p>dick</p>").empty());
}

TEST(TextSearch, SnippetKeepsWholeWordsAround) {
  const std::string long_text = "one two three four five six seven eight nine ten eleven twelve ";
  const auto matches = searchBody("target", "<p>" + long_text + "target" + " " + long_text + long_text + "</p>");
  ASSERT_EQ(matches.size(), 1u);
  EXPECT_EQ(matches[0].snippet.rfind("\xE2\x80\xA6"
                                     "six seven eight nine ten eleven twelve target one two",
                                     0),
            0u)
      << matches[0].snippet;
  EXPECT_TRUE(matches[0].snippet.ends_with("\xE2\x80\xA6"));
}

TEST(TextSearch, ReportsNeighbouringMatches) {
  const auto matches = searchBody("aa", "<p>aaaa aa</p>");
  ASSERT_EQ(matches.size(), 3u);
  EXPECT_EQ(matches[1].start, 2u);
  EXPECT_EQ(matches[2].start, 5u);
}

TEST(TextSearch, StopsWhenAskedAndKeepsMatchesBeforeAFault) {
  EXPECT_EQ(search("a", "<html><body><p>a a a a a</p></body></html>", 5, 2).size(), 2u);
  bool wellFormed = true;
  EXPECT_EQ(search("whale", "<html><body><p>whale</p></i>", 64, 9, &wellFormed).size(), 1u);
  EXPECT_FALSE(wellFormed);
}

TEST(TextSearch, RefusesAnEmptyQuery) {
  EXPECT_FALSE(TextSearch(" \xC2\xAD ", [](auto&&) { return true; }).ready());
}

TEST(TextSearch, SelectionLosesThePunctuationAroundIt) {
  EXPECT_EQ(TextSearch::phrase("\xE2\x80\x9Cwhale,\xE2\x80\x9D"), "whale");
  EXPECT_EQ(TextSearch::phrase("don't\nstop."), "don't stop");
  EXPECT_EQ(TextSearch::phrase("\xE2\x80\xA6"), "");
  EXPECT_EQ(TextSearch::phrase(std::string(200, 'a')).size(), TextSearch::MAX_QUERY);
}

TEST(TextSearch, LongCombiningRunKeepsSnippetOnUtf8Boundary) {
  std::string text = "a";
  for (int i = 0; i < 10000; ++i) text += "\xcc\x81";
  auto matches = searchBody("ab", text + "b");
  ASSERT_EQ(matches.size(), 1u);
  EXPECT_EQ(matches.front().end, 10002u);
  const auto& snippet = matches.front().snippet;
  ASSERT_FALSE(snippet.empty());
  EXPECT_LE(snippet.size(), 512u);
  EXPECT_EQ(snippet.front(), '\xcc');
}
