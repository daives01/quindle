#include "NewsSetup.h"

namespace news {

Setup::Setup() : sync(store, [this] { return worker.cancelled(); }) { store.load(); }

void Setup::describe(JsonDocument& doc) const {
  // The worker owns everything else until it is done.
  if (worker.running()) {
    doc["busy"] = true;
    return;
  }
  if (!store.available()) {
    doc["error"] = "Could not read the news list";
    return;
  }
  const JsonArray feeds = doc["feeds"].to<JsonArray>();
  for (const Feed& feed : store.feeds) {
    const JsonObject to = feeds.add<JsonObject>();
    to["id"] = feed.id;
    to["title"] = feed.title.empty() ? feed.url : feed.title;
    to["url"] = feed.url;
  }
  const JsonArray found = doc["choices"].to<JsonArray>();
  for (const FeedLink& link : choices) {
    const JsonObject to = found.add<JsonObject>();
    to["title"] = link.title;
    to["url"] = link.url;
  }
  switch (result) {
    case Sync::Result::Ok:
    case Sync::Result::Cancelled:
      break;
    case Sync::Result::NoConnection:
    case Sync::Result::NotFound:
      doc["error"] = "Nothing found at that address";
      break;
    case Sync::Result::NoFeed:
      doc["error"] = "No feed at that address";
      break;
    case Sync::Result::Card:
      doc["error"] = "Could not write to the SD card";
      break;
  }
}

bool Setup::change(const JsonDocument& request) {
  if (worker.running() || !store.available()) return false;
  result = Sync::Result::Ok;
  choices.clear();
  if (request["import"].is<JsonArrayConst>()) return import(request["import"]);
  if (const uint32_t id = request["remove"] | 0u) {
    store.removeFeed(id);
    return store.save();
  }
  typed = request["add"] | "";
  if (addressesFor(typed).empty()) {
    result = Sync::Result::NotFound;
    return true;
  }
  return worker.start([this] { result = sync.add(typed, choices); });
}

// Imported feeds are fetched by the next refresh on the reader.
bool Setup::import(const JsonArrayConst links) {
  for (JsonObjectConst link : links) {
    const auto addresses = addressesFor(link["url"] | "");
    if (addresses.empty()) continue;
    Feed feed;
    feed.url = addresses.front();
    feed.id = hashOf(feed.url);
    feed.title = link["title"] | "";
    if (feed.title.empty()) feed.title = siteName(feed.url);
    if (!store.feed(feed.id)) store.feeds.push_back(std::move(feed));
  }
  return store.save();
}

}  // namespace news
