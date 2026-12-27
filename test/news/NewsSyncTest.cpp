#include <HalClock.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "network/HttpDownloader.h"
#include "news/NewsSync.h"

namespace {
std::string feedXml;
bool hasPsram = true;

size_t articleFiles(const auto& files) {
  return std::count_if(files.begin(), files.end(), [](const auto& file) { return file.first.ends_with(".epub"); });
}

class NewsSync : public testing::Test {
 protected:
  news::Store store;
  news::Sync sync{store, [] { return false; }};

  void SetUp() override {
    fake::reset();
    fake::chipNow = 1798379462;
    hasPsram = true;
    feedXml.clear();
    store.load();
    store.feeds.push_back({1, "Feed", "https://example.org/feed", false, {}});
    ASSERT_TRUE(store.save());
  }
};

TEST_F(NewsSync, FailedIndexSaveRollsBackArticlesAndDownloads) {
  feedXml = "<rss><channel><item><guid>old</guid><title>Kept</title></item></channel></rss>";
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  ASSERT_EQ(store.articles.size(), 1u);
  const auto original = store.articles.front().path();

  feedXml = R"(<rss><channel><item><guid>new</guid><title>Post</title></item>
    <item><guid>book</guid><enclosure url="https://example.org/book.epub"/></item></channel></rss>)";
  fake::failWritePath = "/.crosspoint/news/news.json";
  EXPECT_EQ(sync.refresh(), news::Sync::Result::Card);
  ASSERT_EQ(store.articles.size(), 1u);
  EXPECT_EQ(store.articles.front().path(), original);
  EXPECT_TRUE(Storage.exists(original.c_str()));
  EXPECT_EQ(articleFiles(fake::files), 1u);

  fake::failWritePath.clear();
  EXPECT_EQ(sync.refresh(), news::Sync::Result::Ok);
  EXPECT_EQ(store.articles.size(), 3u);
  EXPECT_EQ(articleFiles(fake::files), 3u);
}

TEST_F(NewsSync, FailedAddLeavesNoFeedOrFiles) {
  feedXml = "<rss><channel><item><title>Article</title></item></channel></rss>";
  std::vector<news::FeedLink> choices;
  fake::failWritePath = "/.crosspoint/news/news.json";
  EXPECT_EQ(sync.add("https://example.org/new", choices), news::Sync::Result::Card);
  EXPECT_EQ(sync.added(), 0u);
  EXPECT_EQ(store.feeds.size(), 1u);
  EXPECT_TRUE(store.articles.empty());
  EXPECT_EQ(articleFiles(fake::files), 0u);
}

TEST_F(NewsSync, KeepsAnOlderAnonymousPostWhenAnotherHasTheSameTitle) {
  // "Daily0" was the fallback key for an undated post named Daily.
  feedXml = R"(<rss><channel><item><guid>Daily0</guid><title>Daily</title>
    <description>Original</description></item></channel></rss>)";
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  ASSERT_EQ(store.articles.size(), 1u);
  const auto original = store.articles.front().id;
  store.articles.front().read = store.articles.front().starred = true;
  ASSERT_TRUE(store.save());

  fake::writesByPath.clear();
  feedXml = R"(<rss><channel>
    <item><title>Daily</title><description>Different</description></item>
    <item><title>Daily</title><description>Original</description></item>
    </channel></rss>)";
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  store.load();
  ASSERT_EQ(store.articles.size(), 2u);
  ASSERT_NE(store.article(original), nullptr);
  EXPECT_TRUE(store.article(original)->read && store.article(original)->starred);
  EXPECT_EQ(store.unread(1), 1);
  EXPECT_EQ(articleFiles(fake::writesByPath), 1u);
}

TEST_F(NewsSync, OldestFirstWritesOnlyTheNewestArticles) {
  feedXml = "<rss><channel>";
  for (int i = 0; i < 300; ++i) {
    char stamp[32];
    snprintf(stamp, sizeof(stamp), "2025-04-07T%02d:%02d:00Z", i / 60, i % 60);
    feedXml += "<item><title>Post " + std::to_string(i) + "</title><pubDate>" + stamp +
               "</pubDate><description>Article</description></item>";
  }
  feedXml += "</channel></rss>";
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  ASSERT_EQ(store.articles.size(), 20u);
  EXPECT_EQ(store.articles.front().title, "Post 299");
  EXPECT_EQ(store.articles.back().title, "Post 280");
  EXPECT_EQ(articleFiles(fake::writesByPath), 20u);
  fake::writesByPath.clear();
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  EXPECT_EQ(articleFiles(fake::writesByPath), 0u);
}

TEST_F(NewsSync, SpilledBodiesStayWithTheirArticlesAcrossFailures) {
  hasPsram = false;
  feedXml = R"(<rss><channel>
    <item><title>First</title><description>Earlier body</description><pubDate>2025-04-07</pubDate></item>
    <item><title>Last</title><description>Later body</description><pubDate>2025-04-08</pubDate></item>
    </channel></rss>)";
  fake::failRead = 1;
  EXPECT_EQ(sync.refresh(), news::Sync::Result::Card);
  EXPECT_FALSE(Storage.exists("/.crosspoint/news/bodies.tmp"));
  EXPECT_EQ(articleFiles(fake::files), 0u);
  EXPECT_TRUE(store.feeds.front().seen.empty());

  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  EXPECT_FALSE(Storage.exists("/.crosspoint/news/bodies.tmp"));
  ASSERT_EQ(store.articles.size(), 2u);
  const auto& bytes = fake::files.at(store.articles.front().path())->bytes;
  EXPECT_EQ(store.articles.front().title, "Last");
  EXPECT_NE(std::string(bytes.begin(), bytes.end()).find("<p>Later body</p>"), std::string::npos);
}

TEST_F(NewsSync, CancellationDuringTheLastWriteDoesNotPublishTheFeed) {
  feedXml = "<rss><channel><item><title>Only post</title></item></channel></rss>";
  news::Sync cancellable(store, [] { return articleFiles(fake::writesByPath) != 0; });
  EXPECT_EQ(cancellable.refresh(), news::Sync::Result::Cancelled);
  EXPECT_TRUE(store.feeds.front().seen.empty());
  EXPECT_TRUE(store.articles.empty());
  EXPECT_EQ(articleFiles(fake::files), 0u);
}
}  // namespace

HalMemory::PsramBuffer HalMemory::allocatePsram(const size_t size) {
  return PsramBuffer(hasPsram ? static_cast<uint8_t*>(std::malloc(size)) : nullptr);
}

void HalMemory::PsramDeleter::operator()(uint8_t* data) const { std::free(data); }

bool HttpDownloader::fetchUrl(const std::string&, const DataCallback& onData, const FetchOptions&) {
  return onData(reinterpret_cast<const uint8_t*>(feedXml.data()), feedXml.size());
}

int HttpDownloader::lastStatus() { return 200; }

HttpDownloader::DownloadError HttpDownloader::downloadToFile(const std::string&, const std::string& path,
                                                             ProgressCallback, const bool*, const std::string&,
                                                             const std::string&, const std::vector<Header>&, bool) {
  fake::add(path, "download");
  return OK;
}
