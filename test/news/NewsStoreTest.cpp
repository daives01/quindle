#include <HalStorage.h>
#include <gtest/gtest.h>

#include "news/NewsStore.h"

bool removeBookFile(const std::string& path) { return Storage.remove(path.c_str()); }

namespace {
constexpr char INDEX[] = "/.crosspoint/news/news.json";

TEST(NewsStore, KeepsArticlesUntilIndexCommit) {
  fake::reset();
  news::Store store;
  store.load();
  store.feeds.push_back({1, "Feed", "https://example.org/feed", false, {}});
  store.articles.push_back({42, 1, 123, "Article", ""});
  const auto path = store.articles.front().path();
  fake::add(path, "epub");
  ASSERT_TRUE(store.save());

  fake::failWritePath = INDEX;
  store.prune(1, 0);
  EXPECT_FALSE(store.save());
  EXPECT_NE(store.article(42), nullptr);
  EXPECT_TRUE(Storage.exists(path.c_str()));

  fake::failWritePath.clear();
  store.removeFeed(1);
  EXPECT_TRUE(Storage.exists(path.c_str()));
  ASSERT_TRUE(store.save());
  EXPECT_FALSE(Storage.exists(path.c_str()));
}

TEST(NewsStore, DoesNotOverwriteUnreadableIndex) {
  fake::reset();
  fake::add(INDEX, "{");
  news::Store store;
  store.load();
  EXPECT_FALSE(store.available());
  EXPECT_FALSE(store.save());
  EXPECT_EQ(Storage.open(INDEX).size(), 1u);
}
}  // namespace
