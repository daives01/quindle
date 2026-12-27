#include <expat.h>
#include <gtest/gtest.h>

#include <random>

#include "news/ArticleEpub.h"
#include "news/ArticleHtml.h"
#include "news/FeedFinder.h"
#include "news/FeedParser.h"

using namespace news;

namespace {

struct Parsed {
  bool isFeed = false;
  bool complete = false;
  std::string title;
  std::vector<FeedItem> items;
};

Parsed parse(const std::string& xml, const size_t chunk = 7, const size_t limit = 100) {
  Parsed result;
  FeedParser parser([&](FeedItem&& item) {
    result.items.push_back(std::move(item));
    return result.items.size() < limit;
  });
  for (size_t i = 0; i < xml.size(); i += chunk) {
    if (!parser.feed(xml.data() + i, std::min(chunk, xml.size() - i))) break;
  }
  result.complete = parser.finish();
  result.isFeed = parser.isFeed();
  result.title = parser.title();
  return result;
}

bool wellFormed(const std::string& body) {
  XML_Parser parser = XML_ParserCreate(nullptr);
  const std::string page = "<x>" + body + "</x>";
  const bool ok = XML_Parse(parser, page.data(), static_cast<int>(page.size()), XML_TRUE) == XML_STATUS_OK;
  XML_ParserFree(parser);
  return ok;
}

}  // namespace

TEST(FeedParser, ReadsRss) {
  const auto feed = parse(R"(
<?xml version="1.0"?><rss version="2.0" xmlns:content="c" xmlns:media="m" xmlns:dc="d"><channel>
<title>My &amp; Site</title><link>https://a.example</link><image><title>Logo</title></image>
<item><title><![CDATA[One &#8217;tis <b>bold</b>]]></title><link>https://a.example/1</link><guid>g1</guid>
<media:content><media:title>Wrong</media:title></media:content><dc:creator>Ann</dc:creator>
<pubDate>Sat, 26 Dec 2026 10:00:00 -0500</pubDate><description>Short</description>
<content:encoded><![CDATA[<p>Long text</p>]]></content:encoded></item>
<item><title>Two</title><link>https://a.example/2</link><description>&lt;p&gt;Only&nbsp;this&lt;/p&gt;</description></item>
</channel></rss>)");
  EXPECT_TRUE(feed.isFeed);
  EXPECT_EQ(feed.title, "My & Site");
  ASSERT_EQ(feed.items.size(), 2u);
  EXPECT_EQ(feed.items[0].title, "One ’tis bold");
  EXPECT_EQ(feed.items[0].id, "g1");
  EXPECT_EQ(feed.items[0].author, "Ann");
  EXPECT_EQ(feed.items[0].html, "<p>Long text</p>");
  EXPECT_EQ(feed.items[0].date, 1798297200);
  EXPECT_EQ(feed.items[1].id, "https://a.example/2");
  EXPECT_EQ(feed.items[1].html, "<p>Only\xC2\xA0this</p>");
}

TEST(FeedParser, ReadsAtom) {
  const auto feed = parse(R"(<feed xmlns="http://www.w3.org/2005/Atom"><title>Blog</title>
<author><name>Site</name></author>
<entry><title type="text">A &lt; B</title><id>urn:1</id><link rel="self" href="https://b/self"/>
<link href="https://b/1"/><author><name>Bo</name></author><updated>2026-12-26T10:00:00.5+01:00</updated>
<content type="xhtml"><div xmlns="http://www.w3.org/1999/xhtml"><p>Hi &amp; <em>you</em><br/>x</p></div></content></entry>
<entry><title>Book</title><id>urn:2</id><link rel="enclosure" type="application/epub+zip" href="https://b/x"/></entry>
</feed>)");
  EXPECT_EQ(feed.title, "Blog");
  ASSERT_EQ(feed.items.size(), 2u);
  EXPECT_EQ(feed.items[0].title, "A < B");
  EXPECT_EQ(feed.items[0].link, "https://b/1");
  EXPECT_EQ(feed.items[0].author, "Bo");
  EXPECT_EQ(feed.items[0].date, 1798275600);
  EXPECT_EQ(articleBody(feed.items[0].html), "<p>Hi &amp; <em>you</em><br/>x</p>");
  EXPECT_EQ(feed.items[1].epubUrl, "https://b/x");
}

TEST(FeedParser, ReadsRdf) {
  const auto feed = parse(R"(<rdf:RDF xmlns:rdf="r" xmlns="http://purl.org/rss/1.0/" xmlns:dc="d">
<channel><title>Old</title></channel><item><title>T</title><link>l</link><dc:date>2026-12-26T00:00Z</dc:date></item></rdf:RDF>)");
  EXPECT_EQ(feed.title, "Old");
  ASSERT_EQ(feed.items.size(), 1u);
  EXPECT_EQ(feed.items[0].date, 1798243200);
}

TEST(FeedParser, ForgivesAmpersands) {
  const auto feed = parse(
      "<rss><channel><item><title>AT&T & co&eacute;</title><link><![CDATA[https://a.b/?x=1&y=2]]></link>"
      "<description><![CDATA[a&nbsp;b & c &lt;]]></description></item></channel></rss>");
  ASSERT_EQ(feed.items.size(), 1u);
  EXPECT_EQ(feed.items[0].title, "AT&T & coé");
  EXPECT_EQ(feed.items[0].link, "https://a.b/?x=1&y=2");
  EXPECT_EQ(articleBody(feed.items[0].html),
            "<p>a\xC2\xA0"
            "b &amp; c &lt;</p>");
}

TEST(FeedParser, KeepsItemsBeforeAnError) {
  const auto feed = parse("<rss><channel><item><title>Fine</title></item><item><title>Bad</oops></channel></rss>");
  ASSERT_EQ(feed.items.size(), 1u);
  EXPECT_EQ(feed.items[0].title, "Fine");
  EXPECT_FALSE(feed.complete);
  EXPECT_FALSE(parse("<feed><entry><title>Fine</title></entry>").complete);
}

TEST(FeedParser, ReadsPrefixedEntriesAndDistinguishesUntitledItems) {
  const auto feed = parse(R"(<atom:feed xmlns:atom="http://www.w3.org/2005/Atom" xmlns:media="other">
    <atom:title>Notes</atom:title><media:entry><title>Ignore</title></media:entry>
    <atom:entry><atom:content>One</atom:content></atom:entry>
    <atom:entry><atom:content>Two</atom:content></atom:entry>
  </atom:feed>)",
                          1);
  ASSERT_TRUE(feed.complete);
  EXPECT_EQ(feed.title, "Notes");
  ASSERT_EQ(feed.items.size(), 2u);
  EXPECT_NE(feed.items[0].id, feed.items[1].id);
  const auto rss = parse(R"(<rss:rss xmlns:rss="rss"><rss:channel><rss:item>
    <rss:enclosure url="book.epub"/></rss:item></rss:channel></rss:rss>)");
  ASSERT_EQ(rss.items.size(), 1u);
  EXPECT_EQ(rss.items.front().id, "book.epub");
}

TEST(FeedParser, AnonymousPostsUseMoreThanTheDisplayedTitle) {
  const std::string prefix(500, 'a');
  const auto post = [&](const char* suffix) {
    return "<item><description>" + prefix + suffix + "</description></item>";
  };
  const std::string xml = "<rss><channel>" + post("one") + post("two") + post("one") + "</channel></rss>";
  const auto feed = parse(xml, 1);
  ASSERT_EQ(feed.items.size(), 3u);
  EXPECT_EQ(feed.items[0].title, feed.items[1].title);
  EXPECT_NE(feed.items[0].id, feed.items[1].id);
  EXPECT_EQ(feed.items[0].id, feed.items[2].id);
  const auto replay = parse(xml, xml.size());
  ASSERT_EQ(replay.items.size(), 3u);
  EXPECT_EQ(replay.items[1].id, feed.items[1].id);
}

TEST(FeedParser, FieldLimitKeepsOneCompleteUtf8Prefix) {
  const std::string prefix(2047, 'x');
  const std::string xml = "<rss><channel><title>" + prefix + "€abc</title></channel></rss>";
  EXPECT_EQ(parse(xml, 1).title, prefix);
  EXPECT_EQ(parse(xml, xml.size()).title, prefix);
  const auto atom = parse("<feed><title>" + prefix + "&amp;abc</title></feed>");
  EXPECT_EQ(atom.title, prefix);
}

TEST(FeedParser, KnowsWhatIsNotAFeed) {
  EXPECT_FALSE(parse("<!DOCTYPE html><html><head><title>x</title></head></html>").isFeed);
  EXPECT_FALSE(parse("{\"a\":1}").isFeed);
  EXPECT_FALSE(parse("").isFeed);
}

TEST(FeedParser, StopsWhenAsked) {
  const auto feed =
      parse("<rss><channel><item><title>1</title></item><item><title>2</title></item></channel></rss>", 7, 1);
  EXPECT_EQ(feed.items.size(), 1u);
}

TEST(FeedParser, ReadsOtherEncodings) {
  const auto feed = parse(
      "<?xml version=\"1.0\" encoding=\"windows-1252\"?><rss><channel><title>caf\xE9 "
      "\x93q\x94</title></channel></rss>");
  EXPECT_EQ(feed.title, "café “q”");
}

TEST(FeedParser, NamesUntitledItems) {
  const auto feed = parse("<rss><channel><item><description>" + std::string(30, 'a') + " " + std::string(30, 'b') +
                          " " + std::string(60, 'c') + "</description></item></channel></rss>");
  ASSERT_EQ(feed.items.size(), 1u);
  EXPECT_EQ(feed.items[0].title, std::string(30, 'a') + " " + std::string(30, 'b') + "…");
}

TEST(FeedDate, ReadsCommonForms) {
  EXPECT_EQ(parseFeedDate("Thu, 01 Jan 1970 00:00:10 GMT"), 10);
  EXPECT_EQ(parseFeedDate("26 Dec 2026 10:00 EST"), 1798297200);
  EXPECT_EQ(parseFeedDate("Sat, 26 Dec 26 15:00:00 +0000"), 1798297200);
  EXPECT_EQ(parseFeedDate("Sat, 26-Dec-2026 15:00:00 GMT"), 1798297200);
  EXPECT_EQ(parseFeedDate("2026-12-26"), 1798243200);
  EXPECT_EQ(parseFeedDate("2026-12-26 15:00:00"), 1798297200);
  EXPECT_EQ(parseFeedDate("2026-02-29"), 0);
  EXPECT_GT(parseFeedDate("2024-02-29"), 0);
  EXPECT_EQ(parseFeedDate("yesterday"), 0);
  EXPECT_EQ(parseFeedDate(""), 0);
}

TEST(ArticleBody, RepairsMarkup) {
  EXPECT_EQ(articleBody("Hello <b>big <i>world</b> again"), "<p>Hello <strong>big <em>world</em></strong> again</p>");
  EXPECT_EQ(articleBody("<p>One<p>Two"), "<p>One</p><p>Two</p>");
  EXPECT_EQ(articleBody("<ul><li>a<li>b<ul><li>c</ul></ul>"), "<ul><li>a</li><li>b<ul><li>c</li></ul></li></ul>");
  EXPECT_EQ(articleBody("a<br><br>b<br/>c"), "<p>a</p><p>b<br/>c</p>");
  EXPECT_EQ(articleBody("<div>a</div><div>b</div>"), "<p>a</p><p>b</p>");
  EXPECT_EQ(articleBody("</p></div>x</em>"), "<p>x</p>");
  EXPECT_EQ(articleBody("<blockquote>q</blockquote>"), "<blockquote><p>q</p></blockquote>");
}

TEST(ArticleBody, DropsWhatCannotBeRead) {
  EXPECT_EQ(articleBody("<p><img src=\"a>b\"></p><p>x<script>if (a<b) {}</script></p><!-- <p>no</p> -->"), "<p>x</p>");
  EXPECT_EQ(articleBody("<figure><img><figcaption>cap</figcaption></figure>y"), "<p>y</p>");
}

TEST(ArticleBody, KeepsSpacesAndCode) {
  EXPECT_EQ(articleBody("a <a href='x'>link</a> b"), "<p>a link b</p>");
  EXPECT_EQ(articleBody("one <em>two</em> three"), "<p>one <em>two</em> three</p>");
  EXPECT_EQ(articleBody("<pre><code>a\n  b &lt; c</code></pre>"), "<pre>a\n  b &lt; c</pre>");
  EXPECT_EQ(articleBody("AT&T &amp; 5 < 6 &bogus; &#x1F600; &#0;"),
            "<p>AT&amp;T &amp; 5 &lt; 6 &amp;bogus; \xF0\x9F\x98\x80</p>");
}

TEST(ArticleBody, IsAlwaysWellFormed) {
  const char* PARTS[] = {
      "<p>",   "</p>",          "<ul>",         "</ul>",    "<li>",      "</li>", "<b>", "</b>",       "<i>",
      "</i>",  "<br>",          "<pre>",        "</pre>",   "text ",     "&amp;", "&",   "<",          ">",
      "<div>", "</div>",        "<hr>",         "<code>",   "</code>",   " ",     "\n",  "<h1>",       "</h1>",
      "\x01",  "</blockquote>", "<blockquote>", "<script>", "</script>", "<!--",  "-->", "<a href=\"", "\">",
      "é"};
  std::mt19937 random(1);
  for (int round = 0; round < 20000; ++round) {
    std::string html;
    for (int i = random() % 40; i > 0; --i) html += PARTS[random() % std::size(PARTS)];
    const std::string body = articleBody(html);
    ASSERT_TRUE(wellFormed(body)) << html << "\n" << body;
  }
}

TEST(FeedFinder, CompletesAddresses) {
  using List = std::vector<std::string>;
  EXPECT_EQ(addressesFor(" theverge.com "), (List{"https://theverge.com", "http://theverge.com"}));
  EXPECT_EQ(addressesFor("macmini.local:8080/feed"),
            (List{"http://macmini.local:8080/feed", "https://macmini.local:8080/feed"}));
  EXPECT_EQ(addressesFor("192.168.1.5:80").front(), "http://192.168.1.5:80");
  EXPECT_EQ(addressesFor("macmini:8080").front(), "http://macmini:8080");
  EXPECT_EQ(addressesFor("HTTPS://a.b/C"), (List{"https://a.b/C"}));
  EXPECT_EQ(addressesFor("feed:https://a.b/c"), (List{"https://a.b/c"}));
  EXPECT_TRUE(addressesFor("two words").empty());
  EXPECT_TRUE(addressesFor("ftp://a.b").empty());
  EXPECT_TRUE(addressesFor("").empty());
}

TEST(FeedFinder, ResolvesLinks) {
  EXPECT_EQ(resolveLink("https://a.b/c/d?x", "e.xml"), "https://a.b/c/e.xml");
  EXPECT_EQ(resolveLink("https://a.b", "e.xml"), "https://a.b/e.xml");
  EXPECT_EQ(resolveLink("https://a.b/c/d", "../e"), "https://a.b/e");
  EXPECT_EQ(resolveLink("https://a.b/c/d", "/e"), "https://a.b/e");
  EXPECT_EQ(resolveLink("https://a.b/c", "//z.y/e"), "https://z.y/e");
  EXPECT_EQ(resolveLink("https://a.b/c", "http://z.y/e"), "http://z.y/e");
}

TEST(FeedFinder, FindsFeedsInPages) {
  const auto links = feedsInPage(
      "<html><head><LINK REL=\"alternate\" type='application/rss+xml' title=\"All &amp; more\" href=/rss?a=1&amp;b=2>"
      "<link rel=alternate hreflang=de href=/de><link rel=\"alternate\" type=\"application/atom+xml\" href=\"/atom\"/>"
      "<link rel=stylesheet href=x.css></head>",
      "https://a.b/news/");
  ASSERT_EQ(links.size(), 2u);
  EXPECT_EQ(links[0].title, "All & more");
  EXPECT_EQ(links[0].url, "https://a.b/rss?a=1&b=2");
  EXPECT_EQ(links[1].url, "https://a.b/atom");
}

TEST(FeedFinder, NamesSites) {
  EXPECT_EQ(siteName("https://www.a.b:8080/x"), "a.b");
  EXPECT_EQ(siteName("http://macmini:80"), "macmini");
}

TEST(ArticleEpub, WritesAZip) {
  std::string file;
  ASSERT_TRUE(writeArticleEpub({"T & U", "Site", "Ann", "<p>x</p>"}, 0x12, [&](const void* data, size_t length) {
    file.append(static_cast<const char*>(data), length);
    return true;
  }));
  EXPECT_EQ(file.compare(0, 4, "PK\x03\x04"), 0);
  EXPECT_EQ(file.compare(30, 28, "mimetypeapplication/epub+zip"), 0);
  EXPECT_NE(file.find("T &amp; U"), std::string::npos);
  EXPECT_FALSE(writeArticleEpub({}, 1, [](const void*, size_t) { return false; }));
  if (const char* path = getenv("NEWS_EPUB_OUT")) {
    FILE* out = fopen(path, "wb");
    fwrite(file.data(), 1, file.size(), out);
    fclose(out);
  }
}
