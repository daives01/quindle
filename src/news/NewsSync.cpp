#include "NewsSync.h"

#include <BufferedFile.h>
#include <HalClock.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <SecureHttpClient.h>

#include <algorithm>
#include <cstring>
#include <ctime>

#include "ArticleEpub.h"
#include "ArticleHtml.h"
#include "FeedParser.h"
#include "network/HttpDownloader.h"

namespace news {
namespace {

constexpr size_t FIRST_ARTICLES = 20;
constexpr size_t MAX_ARTICLES = 40;  // in each feed, not counting starred ones
constexpr int MAX_ITEMS = 300;       // read from a feed in one go
constexpr int MAX_BOOKS = 5;         // downloaded for a feed in one refresh
constexpr size_t MAX_PAGE = 512 * 1024;
constexpr size_t MAX_BODY_RAM = 1024 * 1024;
constexpr char BODY_FILE[] = "/.crosspoint/news/bodies.tmp";
constexpr int64_t EARLIEST_CLOCK = 1735689600;  // 2025; before it the clock was never set

struct Candidate {
  SavedArticle article;  // id zero reserves a place for an existing article
  std::string byline;
  HalMemory::PsramBuffer html;
  size_t length = 0;
  size_t offset = 0;
  bool written = false;
};

std::string byline(std::string line, const int64_t date) {
  if (date > 0) {
    const time_t at = static_cast<time_t>(date);
    struct tm utc{};
    gmtime_r(&at, &utc);
    char day[32];
    strftime(day, sizeof(day), "%d %B %Y", &utc);
    if (!line.empty()) line += " · ";
    line += day[0] == '0' ? day + 1 : day;
  }
  return line;
}

// Match the old EPUB exactly before treating a body-based ID as already saved.
// Older versions used the display title plus "0", or just "0" for untitled posts.
bool alreadySaved(Store& store, const Feed& feed, const FeedItem& item) {
  for (const uint32_t id : {hashOf(item.title + "0", feed.id), hashOf("0", feed.id)}) {
    const auto* saved = store.article(id);
    if (!saved || saved->feed != feed.id || saved->title != item.title || !saved->epubUrl.empty()) continue;
    HalFile file;
    if (!Storage.openFileForRead("NEWS", saved->path(), file)) continue;
    serialization::BufferedFileReader in(file, 1024);
    const auto matches = [&](const void* data, size_t length) {
      const auto* bytes = static_cast<const uint8_t*>(data);
      uint8_t block[256];
      while (length) {
        const size_t n = std::min(length, sizeof(block));
        if (in.read(block, n) != n || memcmp(block, bytes, n) != 0) return false;
        bytes += n;
        length -= n;
      }
      return true;
    };
    if (writeArticleEpub({item.title, feed.title, byline(item.author, saved->date), articleBody(item.html)}, id,
                         matches) &&
        in.remaining() == 0)
      return true;
  }
  return false;
}

bool stageBody(Candidate& item, const std::string& html, size_t& retained, HalFile& spill) {
  if (html.empty()) return true;
  item.length = html.size();
  if (item.length <= MAX_BODY_RAM - retained) item.html = HalMemory::allocatePsram(item.length);
  if (item.html) {
    memcpy(item.html.get(), html.data(), item.length);
    retained += item.length;
    return true;
  }
  if (!spill && !Storage.openFileForWrite("NEWS", BODY_FILE, spill)) return false;
  item.offset = spill.position();
  return spill.write(html.data(), item.length) == item.length;
}

bool saveArticle(const Candidate& item, const std::string& source, HalFile& spill) {
  const auto& article = item.article;
  std::unique_ptr<char[]> buffer;
  std::string_view html;
  if (item.html) {
    html = {reinterpret_cast<const char*>(item.html.get()), item.length};
  } else if (item.length) {
    buffer = makeUniqueNoThrow<char[]>(item.length);
    if (!buffer || !spill.seek(item.offset) || spill.read(buffer.get(), item.length) != static_cast<int>(item.length))
      return false;
    html = {buffer.get(), item.length};
  }
  const std::string path = article.path();
  HalFile file;
  if (!Storage.openFileForWrite("NEWS", path, file)) return false;
  serialization::BufferedFileWriter out(file, 4096);
  const bool saved =
      writeArticleEpub({article.title, source, item.byline, articleBody(html)}, article.id,
                       [&](const void* data, const size_t length) { return out.write(data, length) == length; }) &&
      out.flush();
  if (!file.close() || !saved) {
    Storage.remove(path.c_str());
    return false;
  }
  return true;
}

}  // namespace

int64_t Sync::now() const {
  time_t clock = 0;
  if (!halClock.utcNow(clock)) clock = time(nullptr);
  if (clock >= EARLIEST_CLOCK) return clock;
  return store.articles.empty() ? EARLIEST_CLOCK : store.articles.front().date + 1;
}

// Fetches one feed and saves what is new. `page` collects the answer when it is not a feed.
Sync::Result Sync::load(Feed& feed, std::string* page, freeink::SecureHttpClient* session) {
  const size_t limit = feed.seen.empty() ? FIRST_ARTICLES : MAX_ARTICLES;
  const int64_t fetchedAt = now();
  std::vector<Candidate> newest;
  newest.reserve(limit);
  std::vector<uint32_t> listed;
  for (const SavedArticle& article : store.articles) {
    if (article.feed != feed.id || article.starred) continue;
    newest.emplace_back().article.date = article.date;
    if (newest.size() == limit) break;
  }
  int items = 0;
  bool cardFailed = false;
  size_t retained = 0;
  HalFile spill;
  ScopedCleanup cleanup{[&] {
    if (!spill) return;
    spill.close();
    Storage.remove(BODY_FILE);
  }};

  FeedParser parser([&](FeedItem&& item) {
    if (cancelled()) return false;
    const bool more = ++items < MAX_ITEMS;
    const uint32_t id = hashOf(item.id, feed.id);
    if (std::find(listed.begin(), listed.end(), id) != listed.end()) return more;
    listed.push_back(id);
    if (std::find(feed.seen.begin(), feed.seen.end(), id) != feed.seen.end() || store.article(id)) return more;
    if (item.bodyId && alreadySaved(store, feed, item)) return more;

    // Without a date the order of the feed counts.
    if (item.date <= 0 || item.date > fetchedAt) item.date = fetchedAt - items;
    if (newest.size() == limit) {
      const auto& oldest = newest.back();
      if (item.date <= oldest.article.date) return more;
      if (oldest.html) retained -= oldest.length;
      newest.pop_back();
    }

    // Existing articles and earlier feed entries win ties, as in Store::prune.
    const auto pos = std::upper_bound(newest.begin(), newest.end(), item.date,
                                      [](int64_t date, const Candidate& c) { return date > c.article.date; });
    auto& pending = *newest.emplace(pos);
    auto& article = pending.article;
    article.id = id;
    article.feed = feed.id;
    article.date = item.date;
    article.title = std::move(item.title);
    if (!item.epubUrl.empty()) {
      article.epubUrl = resolveLink(feed.url, item.epubUrl);
      return more;
    }
    // Do not create EPUBs for articles a later item in the feed may displace.
    pending.byline = byline(std::move(item.author), item.date);
    cardFailed = !stageBody(pending, item.html, retained, spill);
    return !cardFailed && more;
  });

  Storage.mkdir("/.crosspoint");
  Storage.mkdir(FOLDER);
  HttpDownloader::FetchOptions options;
  const auto valid = [](const std::string& value) {
    return !value.empty() && value.size() <= 256 && value.find_first_of("\r\n") == std::string::npos;
  };
  if (valid(feed.etag))
    options.headers.emplace_back("If-None-Match", feed.etag);
  else if (valid(feed.lastModified))
    options.headers.emplace_back("If-Modified-Since", feed.lastModified);
  std::string etag, lastModified;
  options.session = session;
  options.cancelled = cancelled;
  options.etagOut = &etag;
  options.lastModifiedOut = &lastModified;
  options.accept = "application/rss+xml, application/atom+xml, application/xml;q=0.9, text/xml;q=0.9, */*;q=0.5";
  const bool complete = HttpDownloader::fetchUrl(
      feed.url,
      [&](const uint8_t* data, const size_t length) {
        if (cancelled()) return false;
        const bool wanted = parser.feed(reinterpret_cast<const char*>(data), length);
        if (page && !parser.isFeed() && page->size() + length <= MAX_PAGE) {
          page->append(reinterpret_cast<const char*>(data), length);
          return true;
        }
        return wanted;
      },
      options);
  if (!options.headers.empty() && HttpDownloader::lastStatus() == 304 && !cancelled()) return Result::Ok;
  const bool finished = parser.finish();

  Result result = Result::Ok;
  if (cancelled()) {
    result = Result::Cancelled;
  } else if (cardFailed) {
    result = Result::Card;
  } else if (!parser.isFeed() || (!finished && items == 0)) {
    const int status = HttpDownloader::lastStatus();
    result = complete || (status >= 200 && status < 300) ? Result::NoFeed
             : status > 0                                ? Result::NotFound
                                                         : Result::NoConnection;
  } else {
    const std::string& source = feed.title.empty() ? parser.title() : feed.title;
    for (Candidate& item : newest) {
      if (!item.article.id || !item.article.epubUrl.empty()) continue;
      if (!saveArticle(item, source, spill)) {
        result = Result::Card;
        break;
      }
      item.written = true;
      item.html.reset();
      if (cancelled()) {
        result = Result::Cancelled;
        break;
      }
    }
  }
  if (result != Result::Ok) {
    LOG_ERR("NEWS", "Feed failed: result %d, HTTP %d", static_cast<int>(result), HttpDownloader::lastStatus());
    for (const Candidate& item : newest) {
      if (item.written) Storage.remove(item.article.path().c_str());
    }
    return result;
  }

  // A partial response may still list older items. Keep at most one extra feed's worth.
  if (!complete || !finished) {
    for (const uint32_t id : feed.seen) {
      if (listed.size() == 2 * MAX_ITEMS) break;
      if (std::find(listed.begin(), listed.end(), id) == listed.end()) listed.push_back(id);
    }
  }
  if (complete && finished) {
    if (!valid(etag)) etag.clear();
    if (!valid(lastModified)) lastModified.clear();
    changed |= feed.etag != etag || feed.lastModified != lastModified;
    feed.etag = std::move(etag);
    feed.lastModified = std::move(lastModified);
  }
  changed |= feed.seen != listed || feed.title.empty();
  feed.seen = std::move(listed);
  if (feed.title.empty()) feed.title = parser.title().empty() ? siteName(feed.url) : parser.title();
  const auto before = store.articles.size();
  for (Candidate& item : newest) {
    if (!item.article.id) continue;
    if (item.written) store.fileCreated(item.article.id);
    store.articles.push_back(std::move(item.article));
  }
  changed |= store.articles.size() != before;
  LOG_INF("NEWS", "%d items, %u new", items, static_cast<unsigned>(store.articles.size() - before));
  store.prune(feed.id, limit);
  return Result::Ok;
}

void Sync::downloadBooks(Feed& feed) {
  int tries = 0;
  for (SavedArticle& article : store.articles) {
    if (article.feed != feed.id || article.epubUrl.empty()) continue;
    if (cancelled() || ++tries > MAX_BOOKS) return;
    const auto result = HttpDownloader::downloadToFile(article.epubUrl, article.path(), nullptr, cancelled);
    if (result == HttpDownloader::OK) {
      store.fileCreated(article.id);
      article.epubUrl.clear();
    } else {
      if (!cancelled()) feed.failed = true;
      LOG_ERR("NEWS", "Attached book failed: %d", static_cast<int>(result));
    }
  }
}

Sync::Result Sync::refresh() {
  // An attachment retry can set the failure flag back to its original value.
  auto failed = makeUniqueNoThrow<bool[]>(store.feeds.size());
  changed = !failed;
  if (failed) {
    for (size_t i = 0; i < store.feeds.size(); ++i) failed[i] = store.feeds[i].failed;
  }
  Result result = Result::Ok;
  bool anyAnswered = store.feeds.empty();
  freeink::SecureHttpClient session;
  for (size_t i = 0; i < store.feeds.size() && !cancelled(); ++i) {
    current = static_cast<int>(i);
    Feed& feed = store.feeds[i];
    const Result loaded = load(feed, nullptr, &session);
    if (loaded == Result::Cancelled) break;
    feed.failed = loaded != Result::Ok;
    anyAnswered = anyAnswered || loaded != Result::NoConnection;
    if (loaded == Result::Card) {
      result = Result::Card;
      break;
    }
  }
  session.end();
  if (result == Result::Ok) {
    for (size_t i = 0; i < store.feeds.size() && !cancelled(); ++i) {
      if (store.feeds[i].failed) continue;
      current = static_cast<int>(i);
      downloadBooks(store.feeds[i]);
    }
  }
  if (failed) {
    for (size_t i = 0; i < store.feeds.size(); ++i) changed |= failed[i] != store.feeds[i].failed;
  }
  if ((changed || store.hasPendingFiles()) && !store.save()) return Result::Card;
  if (cancelled()) return Result::Cancelled;
  return anyAnswered ? result : Result::NoConnection;
}

Sync::Result Sync::add(const std::string& typed, std::vector<FeedLink>& choices) {
  choices.clear();
  addedId = 0;
  if (!store.available()) return Result::Card;
  const auto tryFeed = [&](const std::string& url, std::string* page) {
    const uint32_t id = hashOf(url);
    if (store.feed(id)) {
      addedId = id;
      return Result::Ok;
    }
    Feed feed;
    feed.id = id;
    feed.url = url;
    const Result result = load(feed, page);
    if (result != Result::Ok) return result;
    store.feeds.push_back(std::move(feed));
    downloadBooks(store.feeds.back());
    if (!store.save()) return Result::Card;
    addedId = id;
    return Result::Ok;
  };

  const std::vector<std::string> addresses = addressesFor(typed);
  Result result = Result::NotFound;
  for (const std::string& address : addresses) {
    std::string page;
    result = tryFeed(address, &page);
    if (result == Result::NoConnection && address != addresses.back()) continue;
    if (result != Result::NoFeed) return result;

    std::vector<FeedLink> links = feedsInPage(page, address);
    page = {};
    if (links.size() > 1) {
      choices = std::move(links);
      return Result::Ok;
    }
    if (links.size() == 1) return tryFeed(links.front().url, nullptr);
    // Not announced; most sites keep it in one of these places.
    for (const char* guess : {"/feed", "/rss.xml", "/atom.xml", "/index.xml"}) {
      result = tryFeed(resolveLink(address, guess), nullptr);
      if (result == Result::Ok || result == Result::Cancelled || result == Result::Card) return result;
    }
    return Result::NoFeed;
  }
  return result;
}

}  // namespace news
