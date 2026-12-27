#pragma once

#include <expat.h>

#include <cstdint>
#include <functional>
#include <string>

namespace news {

struct FeedItem {
  std::string id;     // feed ID, link, or fallback key
  std::string title;  // plain text
  std::string link;
  std::string author;
  std::string html;
  std::string epubUrl;  // a book attached to the item
  int64_t date = 0;     // UTC seconds, 0 when missing
  bool bodyId = false;  // older versions keyed these posts by title alone
};

// Seconds since 1970 for the date formats of RSS and Atom, or 0.
int64_t parseFeedDate(const std::string& text);

// Reads RSS 0.9x/1.0/2.0 and Atom as the bytes arrive. Items before a syntax error still count.
class FeedParser {
 public:
  // Returns false to stop reading.
  using ItemHandler = std::function<bool(FeedItem&&)>;

  explicit FeedParser(ItemHandler onItem);
  ~FeedParser();
  FeedParser(const FeedParser&) = delete;
  FeedParser& operator=(const FeedParser&) = delete;

  // False once there is no point in sending more.
  bool feed(const char* data, size_t length);
  // False for a truncated response, malformed XML, or an early stop by the handler.
  bool finish();

  bool isFeed() const { return feedSeen; }
  const std::string& title() const { return feedTitle; }

 private:
  enum class Field : uint8_t { None, FeedTitle, Id, Title, Link, Date, Updated, Author, Summary, Content };

  bool parse(const char* data, size_t length);
  bool parseReference();
  void start(const char* name, const char** attributes);
  void end(const char* name);
  void text(const char* data, size_t length);
  void tag(const char* local, bool closing);
  Field fieldFor(const char* name) const;
  void finishItem();

  XML_Parser parser = nullptr;
  ItemHandler onItem;
  FeedItem item;
  std::string summary, content, updated;
  std::string value;
  std::string reference;  // an unfinished &name;
  std::string feedTitle;
  int depth = 0;
  int itemDepth = 0;
  int fieldDepth = 0;
  size_t fieldLimit = 0;
  Field field = Field::None;
  bool feedSeen = false;
  bool atom = false;
  bool markup = false;   // the field holds elements, not text
  bool escaped = false;  // plain Atom text: escape it, as the rest of the code expects HTML
  bool anyInput = false;
  bool wide = false;  // UTF-16
  bool stopped = false;
};

}  // namespace news
