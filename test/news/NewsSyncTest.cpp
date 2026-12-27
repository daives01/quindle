#include <HalClock.h>
#include <HalStorage.h>
#include <gtest/gtest.h>

#include <algorithm>

#include "network/HttpDownloader.h"
#include "news/NewsSync.h"

namespace {
std::string feedXml;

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
}  // namespace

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
