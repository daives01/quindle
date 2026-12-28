#include <HalClock.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "network/HttpDownloader.h"
#include "network/TransferBuffer.h"
#include "news/NewsSync.h"

namespace {
std::string feedXml, etag, modified;
std::vector<HttpDownloader::Header> headers;
int status = 200;
bool hasPsram = true;
bool downloadStarted = false;
bool failDownload = false;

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
    downloadStarted = false;
    failDownload = false;
    feedXml.clear();
    status = 200;
    etag.clear();
    modified.clear();
    store.load();
    store.feeds.push_back({1, "Feed", "https://example.org/feed", false, {}});
    ASSERT_TRUE(store.save());
  }
};

TEST_F(NewsSync, UnchangedFeedKeepsSeenIdsAndRetriesPendingBooks) {
  feedXml = "<rss><channel><item><guid>old</guid><title>Kept</title></item></channel></rss>";
  etag = "W/\"one\"";
  modified = "Sun, 27 Dec 2026 00:00:00 GMT";
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  store.load();
  const auto seen = store.feeds.front().seen;
  ASSERT_FALSE(seen.empty());
  store.articles.push_back({42, 1, 123, "Book", "https://example.org/book.epub"});
  status = 304;
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  ASSERT_EQ(headers.size(), 1u);
  EXPECT_EQ(headers.front(), HttpDownloader::Header("If-None-Match", etag));
  EXPECT_EQ(store.feeds.front().seen, seen);
  EXPECT_TRUE(Storage.exists(store.article(42)->path().c_str()));
  status = 200;
  etag.clear();
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  feedXml = "<rss><channel><item><guid>new</guid></item>";
  etag = "partial";
  sync.refresh();
  ASSERT_EQ(headers.size(), 1u);
  EXPECT_EQ(headers.front(), HttpDownloader::Header("If-Modified-Since", modified));
  EXPECT_TRUE(store.feeds.front().etag.empty());
}

TEST_F(NewsSync, UnchangedRefreshSkipsIndexUntilValidatorChanges) {
  feedXml = "<rss><channel><item><guid>old</guid><title>Kept</title></item></channel></rss>";
  etag = "one";
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  fake::failWritePath = "/.crosspoint/news/news.json";
  status = 304;
  EXPECT_EQ(sync.refresh(), news::Sync::Result::Ok);
  status = 200;
  EXPECT_EQ(sync.refresh(), news::Sync::Result::Ok);
  etag = "two";
  EXPECT_EQ(sync.refresh(), news::Sync::Result::Card);
  EXPECT_EQ(store.feeds.front().etag, "one");
}

TEST_F(NewsSync, CancelPendingBookBeforeFirstChunk) {
  store.feeds.front().etag = "unchanged";
  store.articles.push_back({42, 1, 123, "Book", "https://example.org/book.epub"});
  status = 304;
  news::Sync cancellable(store, [] { return downloadStarted; });
  EXPECT_EQ(cancellable.refresh(), news::Sync::Result::Cancelled);
  EXPECT_FALSE(Storage.exists(store.article(42)->path().c_str()));
  EXPECT_FALSE(store.article(42)->epubUrl.empty());
}

TEST_F(NewsSync, FailedAttachmentMarksFeedUntilRetrySucceeds) {
  feedXml =
      R"(<rss><channel><item><guid>book</guid><enclosure url="https://example.org/book.epub"/></item></channel></rss>)";
  etag = "one";
  failDownload = true;
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  store.load();
  EXPECT_TRUE(store.feeds.front().failed);
  EXPECT_EQ(store.unread(1), 0);

  status = 304;
  failDownload = false;
  ASSERT_EQ(sync.refresh(), news::Sync::Result::Ok);
  store.load();
  EXPECT_FALSE(store.feeds.front().failed);
  EXPECT_EQ(store.unread(1), 1);
}

TEST_F(NewsSync, TransferBufferBatchesAndReportsFinalShortWrite) {
  HalFile file;
  ASSERT_TRUE(Storage.openFileForWrite("", "/stage", file));
  TransferBuffer buffer;
  uint8_t chunk[2048] = {};
  for (int i = 0; i < 9; ++i) ASSERT_TRUE(buffer.write(file, chunk, sizeof(chunk)));
  EXPECT_EQ(fake::writesByPath["/stage"], 1);
  fake::shortWrite = 0;
  EXPECT_FALSE(buffer.close(file));
  EXPECT_FALSE(file);
}

TEST_F(NewsSync, RewindDiscardsBufferedPrefixEvenWithoutPsram) {
  HalFile file;
  TransferBuffer buffer;
  const uint8_t old[] = {1, 2};
  const uint8_t fresh[] = {3, 4};
  ASSERT_TRUE(Storage.openFileForWrite("", "/stage", file));
  ASSERT_TRUE(buffer.write(file, old, sizeof(old)));
  buffer = {};
  ASSERT_TRUE(file.close());
  hasPsram = false;
  ASSERT_TRUE(Storage.openFileForWrite("", "/stage", file));
  ASSERT_TRUE(buffer.write(file, fresh, sizeof(fresh)));
  EXPECT_EQ(fake::files.at("/stage")->bytes, (std::vector<uint8_t>{3, 4}));
  EXPECT_TRUE(buffer.close(file));
}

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

bool HttpDownloader::fetchUrl(const std::string&, const DataCallback& onData, const FetchOptions& options) {
  headers = options.headers;
  if (status == 304) return false;
  *options.etagOut = etag;
  *options.lastModifiedOut = modified;
  return onData(reinterpret_cast<const uint8_t*>(feedXml.data()), feedXml.size());
}

int HttpDownloader::lastStatus() { return status; }

HttpDownloader::DownloadError HttpDownloader::downloadToFile(const std::string&, const std::string& path,
                                                             ProgressCallback, const std::function<bool()>& cancelled,
                                                             const std::string&, const std::string&,
                                                             const std::vector<Header>&, bool) {
  downloadStarted = true;
  if (cancelled && cancelled()) return ABORTED;
  if (failDownload) return HTTP_ERROR;
  fake::add(path, "download");
  return OK;
}
