#include "NewsSync.h"

#include <HalClock.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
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
constexpr int64_t EARLIEST_CLOCK = 1735689600;  // 2025; before it the clock was never set

std::string byline(const FeedItem& item) {
  std::string line = item.author;
  if (item.date > 0) {
    const time_t at = static_cast<time_t>(item.date);
    struct tm utc{};
    gmtime_r(&at, &utc);
    char day[32];
    strftime(day, sizeof(day), "%d %B %Y", &utc);
    if (!line.empty()) line += " · ";
    line += day[0] == '0' ? day + 1 : day;
  }
  return line;
}

bool saveArticle(const SavedArticle& article, const FeedItem& item, const std::string& source) {
  const std::string path = article.path();
  HalFile file;
  if (!Storage.openFileForWrite("NEWS", path, file)) return false;
  const bool saved =
      writeArticleEpub({item.title, source, byline(item), articleBody(item.html)}, article.id,
                       [&](const void* data, const size_t length) { return file.write(data, length) == length; });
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
Sync::Result Sync::load(Feed& feed, std::string* page) {
  const size_t limit = feed.seen.empty() ? FIRST_ARTICLES : MAX_ARTICLES;
  const int64_t fetchedAt = now();
  const std::string givenTitle = feed.title;
  std::vector<SavedArticle> fresh;
  std::vector<uint32_t> listed;
  std::vector<int64_t> dates;  // of the unstarred articles kept, unsorted
  for (const SavedArticle& article : store.articles) {
    if (article.feed == feed.id && !article.starred) dates.push_back(article.date);
  }
  int items = 0;
  bool cardFailed = false;

  FeedParser* reading = nullptr;
  FeedParser parser([&](FeedItem&& item) {
    if (cancelled()) return false;
    const bool more = ++items < MAX_ITEMS;
    const uint32_t id = hashOf(item.id, feed.id);
    if (std::find(listed.begin(), listed.end(), id) != listed.end()) return more;
    listed.push_back(id);
    if (std::find(feed.seen.begin(), feed.seen.end(), id) != feed.seen.end() || store.article(id)) return more;

    // Without a date the order of the feed counts.
    if (item.date <= 0 || item.date > fetchedAt) item.date = fetchedAt - items;
    if (dates.size() >= limit) {
      const auto oldest = std::min_element(dates.begin(), dates.end());
      if (item.date <= *oldest) return more;
      *oldest = item.date;
    } else {
      dates.push_back(item.date);
    }

    SavedArticle article;
    article.id = id;
    article.feed = feed.id;
    article.date = item.date;
    article.title = item.title;
    if (!item.epubUrl.empty()) {
      article.epubUrl = resolveLink(feed.url, item.epubUrl);
    } else {
      const std::string& source = !givenTitle.empty() ? givenTitle : reading->title();
      if (!saveArticle(article, item, source)) {
        cardFailed = true;
        return false;
      }
    }
    fresh.push_back(std::move(article));
    return more;
  });
  reading = &parser;

  Storage.mkdir("/.crosspoint");
  Storage.mkdir(FOLDER);
  HttpDownloader::FetchOptions options;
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
  }
  if (result != Result::Ok) {
    LOG_ERR("NEWS", "Feed failed: result %d, HTTP %d", static_cast<int>(result), HttpDownloader::lastStatus());
    // Articles already written stay only if they made it into the list.
    for (const SavedArticle& article : fresh) {
      if (article.epubUrl.empty()) Storage.remove(article.path().c_str());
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
  feed.seen = std::move(listed);
  if (feed.title.empty()) feed.title = parser.title().empty() ? siteName(feed.url) : parser.title();
  for (SavedArticle& article : fresh) {
    if (article.epubUrl.empty()) store.fileCreated(article.id);
    store.articles.push_back(std::move(article));
  }
  store.prune(feed.id, limit);
  LOG_INF("NEWS", "%d items, %u new", items, static_cast<unsigned>(fresh.size()));
  return Result::Ok;
}

void Sync::downloadBooks(const uint32_t feed) {
  int tries = 0;
  for (SavedArticle& article : store.articles) {
    if (article.feed != feed || article.epubUrl.empty()) continue;
    if (cancelled() || ++tries > MAX_BOOKS) return;
    const auto result = HttpDownloader::downloadToFile(article.epubUrl, article.path());
    if (result == HttpDownloader::OK) {
      store.fileCreated(article.id);
      article.epubUrl.clear();
    } else {
      LOG_ERR("NEWS", "Attached book failed: %d", static_cast<int>(result));
    }
  }
}

Sync::Result Sync::refresh() {
  Result result = Result::Ok;
  bool anyAnswered = store.feeds.empty();
  for (size_t i = 0; i < store.feeds.size() && !cancelled(); ++i) {
    current = static_cast<int>(i);
    Feed& feed = store.feeds[i];
    const Result loaded = load(feed);
    if (loaded == Result::Cancelled) break;
    feed.failed = loaded != Result::Ok;
    anyAnswered = anyAnswered || loaded != Result::NoConnection;
    if (loaded == Result::Card) {
      result = Result::Card;
      break;
    }
    if (loaded == Result::Ok) downloadBooks(feed.id);
  }
  if (!store.save()) return Result::Card;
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
    downloadBooks(id);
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
