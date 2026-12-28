#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace news {

inline constexpr char FOLDER[] = "/.crosspoint/news";

// True for articles saved by News. The reader keeps them out of the recent books.
bool isArticle(std::string_view path);

struct Feed {
  uint32_t id = 0;
  std::string title;
  std::string url;
  bool failed = false;         // the feed or an attached book failed to load
  std::vector<uint32_t> seen;  // items the feed still lists, so removed articles stay away
  std::string etag = {};
  std::string lastModified = {};
};

struct SavedArticle {
  uint32_t id = 0;
  uint32_t feed = 0;
  int64_t date = 0;
  std::string title;
  std::string epubUrl;  // a book still to download; the article shows once this is empty
  bool read = false;
  bool starred = false;

  std::string path() const;
};

// Feeds and saved articles, in one file on the card. Not safe to use from two tasks at once.
class Store {
 public:
  std::vector<Feed> feeds;
  std::vector<SavedArticle> articles;  // newest first

  void load();
  bool available() const { return loaded; }
  // Roll back new files if the next index write fails.
  void fileCreated(uint32_t id) { created.push_back(id); }
  // On failure reloads the previous index. Callers must discard pointers into the store.
  bool save();
  bool hasPendingFiles() const { return !created.empty() || !removed.empty(); }

  Feed* feed(uint32_t id);
  SavedArticle* article(uint32_t id);
  // Removes the feed with its articles, starred ones too.
  void removeFeed(uint32_t id);
  // Sorts, then drops the oldest unstarred articles over the limit of each feed.
  void prune(uint32_t feed, size_t limit);
  int unread(uint32_t feed) const;

 private:
  bool writeIndex() const;
  bool loaded = false;
  std::vector<uint32_t> created;
  std::vector<uint32_t> removed;
};

uint32_t hashOf(const std::string& text, uint32_t seed = 2166136261u);

}  // namespace news
