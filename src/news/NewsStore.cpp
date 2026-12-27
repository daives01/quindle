#include "NewsStore.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>
#include <PersistableStore.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "util/BookCacheUtils.h"

namespace news {
namespace {

constexpr char INDEX[] = "/.crosspoint/news/news.json";

void removeFile(const SavedArticle& article) {
  const std::string path = article.path();
  if (Storage.exists(path.c_str()) && !removeBookFile(path)) LOG_ERR("NEWS", "Could not remove %s", path.c_str());
}

}  // namespace

bool isArticle(const std::string& path) {
  return path.compare(0, sizeof(FOLDER) - 1, FOLDER) == 0 && path.size() > sizeof(FOLDER) &&
         path[sizeof(FOLDER) - 1] == '/';
}

uint32_t hashOf(const std::string& text, uint32_t hash) {
  for (const char c : text) hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
  return hash ? hash : 1;
}

std::string SavedArticle::path() const {
  char name[sizeof(FOLDER) + 16];
  snprintf(name, sizeof(name), "%s/%08lx.epub", FOLDER, static_cast<unsigned long>(id));
  return name;
}

void Store::load() {
  feeds.clear();
  articles.clear();
  JsonDocument doc;
  if (!PersistableStoreBase::readDocFromFile(INDEX, doc)) return;
  for (JsonObjectConst from : doc["feeds"].as<JsonArrayConst>()) {
    Feed feed;
    feed.id = from["id"] | 0u;
    feed.title = from["title"] | "";
    feed.url = from["url"] | "";
    feed.failed = from["failed"] | false;
    if (feed.id == 0 || feed.url.empty()) continue;
    const JsonArrayConst seen = from["seen"].as<JsonArrayConst>();
    feed.seen.reserve(seen.size());
    for (JsonVariantConst id : seen) feed.seen.push_back(id.as<uint32_t>());
    feeds.push_back(std::move(feed));
  }
  const JsonArrayConst saved = doc["articles"].as<JsonArrayConst>();
  articles.reserve(saved.size());
  for (JsonObjectConst from : saved) {
    SavedArticle article;
    article.id = from["id"] | 0u;
    article.feed = from["feed"] | 0u;
    article.date = from["date"] | int64_t{0};
    article.title = from["title"] | "";
    article.epubUrl = from["epub"] | "";
    article.read = from["read"] | false;
    article.starred = from["star"] | false;
    if (article.id != 0 && feed(article.feed)) articles.push_back(std::move(article));
  }
}

bool Store::save() const {
  JsonDocument doc;
  const JsonArray toFeeds = doc["feeds"].to<JsonArray>();
  for (const Feed& feed : feeds) {
    const JsonObject to = toFeeds.add<JsonObject>();
    to["id"] = feed.id;
    to["title"] = feed.title;
    to["url"] = feed.url;
    if (feed.failed) to["failed"] = true;
    const JsonArray seen = to["seen"].to<JsonArray>();
    for (const uint32_t id : feed.seen) seen.add(id);
  }
  const JsonArray toArticles = doc["articles"].to<JsonArray>();
  for (const SavedArticle& article : articles) {
    const JsonObject to = toArticles.add<JsonObject>();
    to["id"] = article.id;
    to["feed"] = article.feed;
    to["date"] = article.date;
    to["title"] = article.title;
    if (!article.epubUrl.empty()) to["epub"] = article.epubUrl;
    if (article.read) to["read"] = true;
    if (article.starred) to["star"] = true;
  }
  if (doc.overflowed()) {
    LOG_ERR("NEWS", "Out of memory saving the article list");
    return false;
  }
  Storage.mkdir("/.crosspoint");
  Storage.mkdir(FOLDER);
  return PersistableStoreBase::writeDocToFile(INDEX, doc);
}

Feed* Store::feed(const uint32_t id) {
  const auto found = std::find_if(feeds.begin(), feeds.end(), [id](const Feed& f) { return f.id == id; });
  return found == feeds.end() ? nullptr : &*found;
}

SavedArticle* Store::article(const uint32_t id) {
  const auto found = std::find_if(articles.begin(), articles.end(), [id](const SavedArticle& a) { return a.id == id; });
  return found == articles.end() ? nullptr : &*found;
}

void Store::removeFeed(const uint32_t id) {
  std::erase_if(articles, [id](const SavedArticle& article) {
    if (article.feed != id) return false;
    removeFile(article);
    return true;
  });
  std::erase_if(feeds, [id](const Feed& feed) { return feed.id == id; });
}

void Store::prune(const uint32_t feed, const size_t limit) {
  std::stable_sort(articles.begin(), articles.end(),
                   [](const SavedArticle& a, const SavedArticle& b) { return a.date > b.date; });
  size_t kept = 0;
  std::erase_if(articles, [&](const SavedArticle& article) {
    if (article.feed != feed || article.starred || ++kept <= limit) return false;
    removeFile(article);
    return true;
  });
}

int Store::unread(const uint32_t feed) const {
  return static_cast<int>(std::count_if(articles.begin(), articles.end(), [feed](const SavedArticle& article) {
    return article.feed == feed && !article.read && article.epubUrl.empty();
  }));
}

}  // namespace news
