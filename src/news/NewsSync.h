#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "FeedFinder.h"
#include "NewsStore.h"

namespace freeink {
class SecureHttpClient;
}

namespace news {

// Fetches feeds into the store. Needs Wi-Fi and blocks; run it off the main loop.
class Sync {
 public:
  enum class Result { Ok, NoConnection, NotFound, NoFeed, Card, Cancelled };

  Sync(Store& store, std::function<bool()> cancelled) : store(store), cancelled(std::move(cancelled)) {}

  // Refreshes every feed. NoConnection only when none of them answered.
  Result refresh();
  // The position in store.feeds that refresh() is at.
  int position() const { return current; }

  // Adds the feed at something typed by hand: a feed's address, or a page that
  // links to one. When the page has several, they go to `choices` instead.
  Result add(const std::string& typed, std::vector<FeedLink>& choices);

  // The feed the last add() saved or found.
  uint32_t added() const { return addedId; }

 private:
  Result load(Feed& feed, std::string* page = nullptr, freeink::SecureHttpClient* session = nullptr);
  void downloadBooks(Feed& feed);
  int64_t now() const;

  bool changed = false;
  Store& store;
  std::function<bool()> cancelled;
  std::atomic<int> current{0};
  uint32_t addedId = 0;
};

}  // namespace news
