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
constexpr size_t MAX_INDEX_BYTES = 1024 * 1024;

std::string articlePath(const uint32_t id) {
  char name[sizeof(FOLDER) + 16];
  snprintf(name, sizeof(name), "%s/%08lx.epub", FOLDER, static_cast<unsigned long>(id));
  return name;
}

}  // namespace

bool isArticle(const std::string_view path) {
  return path.compare(0, sizeof(FOLDER) - 1, FOLDER) == 0 && path.size() > sizeof(FOLDER) &&
         path[sizeof(FOLDER) - 1] == '/';
}

uint32_t hashOf(const std::string& text, uint32_t hash) {
  for (const char c : text) hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
  return hash ? hash : 1;
}

std::string SavedArticle::path() const { return articlePath(id); }

void Store::load() {
  loaded = false;
  created.clear();
  removed.clear();
  feeds.clear();
  articles.clear();
  JsonDocument doc;
  if (!PersistableStoreBase::readDocFromFile(INDEX, doc, MAX_INDEX_BYTES)) {
    loaded = !Storage.exists(INDEX) && !Storage.exists((std::string(INDEX) + ".bak").c_str());
    return;
  }
  if (!doc["feeds"].is<JsonArrayConst>() || !doc["articles"].is<JsonArrayConst>()) return;
  for (JsonObjectConst from : doc["feeds"].as<JsonArrayConst>()) {
    Feed feed;
    feed.id = from["id"] | 0u;
    feed.title = from["title"] | "";
    feed.url = from["url"] | "";
    feed.etag = from["etag"] | "";
    feed.lastModified = from["lastModified"] | "";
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
  loaded = true;
}

bool Store::save() {
  if (!loaded) return false;
  if (!writeIndex()) {
    const auto pending = std::move(created);
    load();
    for (const uint32_t id : pending) {
      const auto* saved = article(id);
      if (saved && saved->epubUrl.empty()) continue;
      const std::string path = articlePath(id);
      if (!Storage.remove(path.c_str())) LOG_ERR("NEWS", "Could not remove %s", path.c_str());
    }
    return false;
  }
  created.clear();
  // A failed index write must leave every article in the previous list readable.
  for (const uint32_t id : removed) {
    const std::string path = articlePath(id);
    if (Storage.exists(path.c_str()) && !removeBookFile(path)) LOG_ERR("NEWS", "Could not remove %s", path.c_str());
  }
  removed.clear();
  return true;
}

bool Store::writeIndex() const {
  JsonDocument doc;
  const JsonArray toFeeds = doc["feeds"].to<JsonArray>();
  for (const Feed& feed : feeds) {
    const JsonObject to = toFeeds.add<JsonObject>();
    to["id"] = feed.id;
    to["title"] = feed.title;
    to["url"] = feed.url;
    if (!feed.etag.empty()) to["etag"] = feed.etag;
    if (!feed.lastModified.empty()) to["lastModified"] = feed.lastModified;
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
  Storage.mkdir("/.crosspoint");
  Storage.mkdir(FOLDER);
  return PersistableStoreBase::writeDocToFile(INDEX, doc, MAX_INDEX_BYTES);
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
  std::erase_if(articles, [this, id](const SavedArticle& article) {
    if (article.feed != id) return false;
    removed.push_back(article.id);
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
    removed.push_back(article.id);
    return true;
  });
}

int Store::unread(const uint32_t feed) const {
  return static_cast<int>(std::count_if(articles.begin(), articles.end(), [feed](const SavedArticle& article) {
    return article.feed == feed && !article.read && article.epubUrl.empty();
  }));
}

}  // namespace news
