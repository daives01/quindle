#include "FeedParser.h"

#include <Epub/htmlEntities.h>
#include <XmlParserUtils.h>
#include <strings.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "ArticleHtml.h"
#include "NewsStore.h"

namespace news {
namespace {

constexpr size_t MAX_BODY = 384 * 1024;
constexpr size_t MAX_LINE = 2048;

const char* attribute(const char** attributes, const char* name) {
  for (; attributes && attributes[0]; attributes += 2) {
    if (strcmp(attributes[0], name) == 0) return attributes[1];
  }
  return "";
}

bool prefixIs(const char* name, const char* prefix) {
  const size_t length = strlen(prefix);
  return strncmp(name, prefix, length) == 0 && name[length] == ':';
}

bool feedElement(const char* name) { return !strchr(name, ':') || prefixIs(name, "atom") || prefixIs(name, "rss"); }

bool isEpub(const std::string_view url, const char* type) {
  if (url.empty()) return false;
  if (strncasecmp(type, "application/epub+zip", 20) == 0) return true;
  const size_t end = std::min(url.find_first_of("?#"), url.size());
  return end > 5 && strncasecmp(url.data() + end - 5, ".epub", 5) == 0;
}

std::string trimmed(const std::string& text) {
  const auto blank = [](const unsigned char c) { return isspace(c) != 0; };
  const auto first = std::find_if_not(text.begin(), text.end(), blank);
  const auto last = std::find_if_not(text.rbegin(), std::make_reverse_iterator(first), blank).base();
  return std::string(first, last);
}

// An address inside CDATA may have had its ampersands escaped.
std::string address(const std::string& text) {
  std::string url = trimmed(text);
  for (size_t pos = 0; (pos = url.find("&amp;", pos)) != std::string::npos; ++pos) url.erase(pos + 1, 4);
  return url;
}

int64_t utcSeconds(int year, const int month, const int day, const int hour, const int minute, const int second) {
  if (year < 1970 || month < 1 || month > 12 || day < 1 || hour < 0 || hour > 23 || minute < 0 || minute > 59 ||
      second < 0 || second > 60)
    return 0;
  constexpr int DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  if (day > DAYS[month - 1] + (month == 2 && leap)) return 0;
  // Days since 1970 in the proleptic Gregorian calendar, with years starting in March.
  year -= month <= 2;
  const int64_t era = year / 400;
  const int64_t yearOfEra = year - era * 400;
  const int64_t dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int64_t days = era * 146097 + yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear - 719468;
  const int64_t seconds = days * 86400 + hour * 3600 + minute * 60 + second;
  return seconds > 0 ? seconds : 0;
}

// "+0200", "-05:00", "Z", "GMT", "EST". Anything unknown counts as UTC.
int zoneSeconds(const char* zone) {
  while (*zone == ' ') ++zone;
  if (*zone == '+' || *zone == '-') {
    int digits[4] = {};
    int count = 0;
    for (const char* p = zone + 1; *p && count < 4; ++p) {
      if (isdigit(static_cast<unsigned char>(*p))) {
        digits[count++] = *p - '0';
      } else if (*p != ':') {
        break;
      }
    }
    const int seconds = (digits[0] * 10 + digits[1]) * 3600 + (digits[2] * 10 + digits[3]) * 60;
    return *zone == '-' ? -seconds : seconds;
  }
  constexpr struct {
    const char* name;
    int hours;
  } ZONES[] = {{"EST", -5}, {"EDT", -4}, {"CST", -6}, {"CDT", -5}, {"MST", -7}, {"MDT", -6}, {"PST", -8}, {"PDT", -7}};
  for (const auto& known : ZONES) {
    if (strncasecmp(zone, known.name, 3) == 0) return known.hours * 3600;
  }
  return 0;
}

int XMLCALL unknownEncoding(void*, const XML_Char*, XML_Encoding* info) {
  // Whatever it claims to be, windows-1252 shows most of it.
  constexpr int HIGH[32] = {0x20AC, -1,     0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                            0x2039, 0x0152, -1,     0x017D, -1,     -1,     0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                            0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, -1,     0x017E, 0x0178};
  for (int i = 0; i < 256; ++i) info->map[i] = i >= 0x80 && i < 0xA0 ? HIGH[i - 0x80] : i;
  info->data = nullptr;
  info->convert = nullptr;
  info->release = nullptr;
  return XML_STATUS_OK;
}

}  // namespace

int64_t parseFeedDate(const std::string& raw) {
  const std::string text = trimmed(raw);
  int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0, used = 0;
  if (sscanf(text.c_str(), "%4d-%2d-%2d%n", &year, &month, &day, &used) == 3) {
    const char* rest = text.c_str() + used;
    const char* zone = "";
    if (*rest == 'T' || *rest == 't' || *rest == ' ') {
      int length = 0;
      if (sscanf(rest + 1, "%2d:%2d%n", &hour, &minute, &length) == 2) {
        zone = rest + 1 + length;
        if (*zone == ':' && sscanf(zone, ":%2d%n", &second, &length) == 1) zone += length;
        if (*zone == '.') {
          ++zone;
          while (isdigit(static_cast<unsigned char>(*zone))) ++zone;
        }
      }
    }
    const int64_t seconds = utcSeconds(year, month, day, hour, minute, second);
    return seconds ? seconds - zoneSeconds(zone) : 0;
  }

  const char* p = text.c_str();
  if (const char* comma = strchr(p, ',')) {
    p = comma + 1;
  } else {
    while (*p && !isdigit(static_cast<unsigned char>(*p))) ++p;
  }
  char name[4] = {};
  if (sscanf(p, "%2d%*[ -]%3[A-Za-z]%n", &day, name, &used) != 2) return 0;
  p += used;
  while (*p && !isdigit(static_cast<unsigned char>(*p))) ++p;
  if (sscanf(p, "%4d%n", &year, &used) != 1) return 0;
  p += used;
  if (year < 100) year += year < 70 ? 2000 : 1900;
  int length = 0;
  if (sscanf(p, " %2d:%2d%n", &hour, &minute, &length) == 2) {
    p += length;
    if (*p == ':' && sscanf(p, ":%2d%n", &second, &length) == 1) p += length;
  }
  constexpr char MONTHS[] = "janfebmaraprmayjunjulaugsepoctnovdec";
  for (char& c : name) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  for (int i = 0; i < 12; ++i) {
    if (strncmp(MONTHS + i * 3, name, 3) == 0) month = i + 1;
  }
  const int64_t seconds = utcSeconds(year, month, day, hour, minute, second);
  return seconds ? seconds - zoneSeconds(p) : 0;
}

FeedParser::FeedParser(ItemHandler handler) : onItem(std::move(handler)) {
  parser = XML_ParserCreate(nullptr);
  if (!parser) {
    stopped = true;
    return;
  }
  XML_SetUserData(parser, this);
  XML_SetUnknownEncodingHandler(parser, unknownEncoding, nullptr);
  XML_SetElementHandler(
      parser,
      [](void* self, const XML_Char* name, const XML_Char** attributes) {
        static_cast<FeedParser*>(self)->start(name, attributes);
      },
      [](void* self, const XML_Char* name) { static_cast<FeedParser*>(self)->end(name); });
  XML_SetCharacterDataHandler(parser, [](void* self, const XML_Char* data, const int length) {
    static_cast<FeedParser*>(self)->text(data, static_cast<size_t>(length));
  });
}

FeedParser::~FeedParser() { destroyXmlParser(parser); }

bool FeedParser::parse(const char* data, const size_t length) {
  if (!stopped && length > 0 && XML_Parse(parser, data, static_cast<int>(length), XML_FALSE) == XML_STATUS_ERROR) {
    stopped = true;
  }
  return !stopped;
}

// Expat refuses HTML entities and bare ampersands; both are common in feeds. Rewritten as numbers
// they mean the same in text and in CDATA, in any encoding.
bool FeedParser::parseReference() {
  std::string fixed = std::move(reference);
  reference.clear();
  const bool complete = fixed.back() == ';' && fixed.size() > 2;
  const auto is = [&](const char* name) { return fixed == name; };
  if (complete && (fixed[1] == '#' || is("&lt;") || is("&gt;") || is("&amp;") || is("&quot;") || is("&apos;"))) {
    return parse(fixed.data(), fixed.size());
  }
  const char* value = complete ? lookupHtmlEntity(fixed.data(), fixed.size()) : nullptr;
  if (value) {
    std::string numbers;
    for (auto* p = reinterpret_cast<const unsigned char*>(value); *p; ++p) {
      const int extra = *p >= 0xF0 ? 3 : *p >= 0xE0 ? 2 : *p >= 0xC0 ? 1 : 0;
      uint32_t codepoint = extra ? *p & (0x3F >> extra) : *p;
      for (int i = 0; i < extra && p[1]; ++i) codepoint = codepoint << 6 | (*++p & 0x3F);
      numbers += "&#" + std::to_string(codepoint) + ";";
    }
    return parse(numbers.data(), numbers.size());
  }
  return parse("&amp;", 5) && parse(fixed.data() + 1, fixed.size() - 1);
}

bool FeedParser::feed(const char* data, size_t length) {
  // Some servers send blank lines before the XML declaration, which expat refuses.
  while (!anyInput && length > 0 && isspace(static_cast<unsigned char>(*data))) {
    ++data;
    --length;
  }
  if (stopped) return false;
  if (length == 0) return true;
  if (!anyInput) wide = static_cast<unsigned char>(*data) >= 0xFE || *data == '\0';
  anyInput = true;
  if (wide) return parse(data, length);

  constexpr size_t MAX_REFERENCE = 32;
  size_t pos = 0;
  while (pos < length) {
    if (!reference.empty()) {
      const char c = data[pos];
      if (c == ';' || (reference.size() < MAX_REFERENCE && (isalnum(static_cast<unsigned char>(c)) || c == '#'))) {
        reference += c;
        ++pos;
        if (c != ';') continue;
      }
      if (!parseReference()) return false;
      continue;
    }
    const auto* next = static_cast<const char*>(memchr(data + pos, '&', length - pos));
    const size_t end = next ? static_cast<size_t>(next - data) : length;
    if (!parse(data + pos, end - pos)) return false;
    pos = end;
    if (next) {
      reference = "&";
      ++pos;
    }
  }
  return true;
}

bool FeedParser::finish() {
  const bool complete =
      !stopped && anyInput && reference.empty() && XML_Parse(parser, "", 0, XML_TRUE) == XML_STATUS_OK;
  stopped = true;
  return complete;
}

FeedParser::Field FeedParser::fieldFor(const char* name) const {
  const char* local = xmlLocalName(name);
  const bool plain = feedElement(name);
  if (itemDepth == 0) {
    return plain && feedTitle.empty() && strcmp(local, "title") == 0 && depth == (atom ? 2 : 3) ? Field::FeedTitle
                                                                                                : Field::None;
  }
  if (atom && depth == itemDepth + 2 && plain && strcmp(local, "name") == 0) return Field::Author;
  if (depth != itemDepth + 1) return Field::None;
  if (prefixIs(name, "content")) return strcmp(local, "encoded") == 0 ? Field::Content : Field::None;
  if (prefixIs(name, "dc")) {
    if (strcmp(local, "date") == 0) return Field::Date;
    return strcmp(local, "creator") == 0 ? Field::Author : Field::None;
  }
  if (!plain) return Field::None;
  constexpr struct {
    const char* name;
    Field field;
  } FIELDS[] = {{"title", Field::Title},     {"guid", Field::Id},
                {"id", Field::Id},           {"link", Field::Link},
                {"pubDate", Field::Date},    {"published", Field::Date},
                {"updated", Field::Updated}, {"description", Field::Summary},
                {"summary", Field::Summary}, {"content", Field::Content}};
  for (const auto& known : FIELDS) {
    if (strcmp(local, known.name) == 0) return known.field;
  }
  return strcmp(local, "author") == 0 && !atom ? Field::Author : Field::None;
}

void FeedParser::start(const char* name, const char** attributes) {
  ++depth;
  const char* local = xmlLocalName(name);
  if (depth == 1) {
    atom = strcmp(local, "feed") == 0;
    feedSeen = atom || strcmp(local, "rss") == 0 || strcmp(local, "RDF") == 0;
    if (!feedSeen) {
      stopped = true;
      XML_StopParser(parser, XML_FALSE);
    }
    return;
  }

  if (field != Field::None) {
    // Elements inside a body are the body. Names lose their prefix, so xhtml:p works too.
    if (markup || field == Field::Summary || field == Field::Content) {
      tag(local, false);
      markup = true;
    }
    return;
  }

  if (itemDepth == 0 && (strcmp(local, "item") == 0 || strcmp(local, "entry") == 0) && feedElement(name)) {
    itemDepth = depth;
    item = {};
    summary.clear();
    content.clear();
    updated.clear();
    return;
  }

  if (itemDepth != 0 && depth == itemDepth + 1 && feedElement(name)) {
    if (strcmp(local, "enclosure") == 0) {
      const std::string_view url = attribute(attributes, "url");
      if (item.epubUrl.empty() && url.size() <= MAX_LINE && isEpub(url, attribute(attributes, "type")))
        item.epubUrl = url;
      return;
    }
    const std::string_view href = attribute(attributes, "href");
    if (strcmp(local, "link") == 0 && !href.empty()) {
      if (href.size() > MAX_LINE) return;
      const char* rel = attribute(attributes, "rel");
      if (isEpub(href, attribute(attributes, "type"))) {
        if (item.epubUrl.empty()) item.epubUrl = href;
      } else if ((*rel == '\0' || strcmp(rel, "alternate") == 0) && item.link.empty()) {
        item.link = href;
      }
      return;
    }
  }

  field = fieldFor(name);
  if (field == Field::None) return;
  fieldDepth = depth;
  fieldLimit = field == Field::Summary || field == Field::Content ? MAX_BODY : MAX_LINE;
  value.clear();
  const char* type = attribute(attributes, "type");
  markup = atom && strcmp(type, "xhtml") == 0;
  escaped = atom && (*type == '\0' || strcmp(type, "text") == 0);
}

void FeedParser::tag(const char* local, const bool closing) {
  if (!fieldLimit) return;
  const bool single = strcmp(local, "br") == 0 || strcmp(local, "hr") == 0;
  if (closing && single) return;
  if (value.size() + strlen(local) + 2 + (closing || single) > fieldLimit) {
    fieldLimit = 0;
    return;
  }
  value += closing ? "</" : "<";
  value += local;
  value += single ? "/>" : ">";
}

void FeedParser::text(const char* data, const size_t length) {
  if (field == Field::None || !fieldLimit) return;
  if (markup || escaped) {
    if (!appendXmlText(value, data, length, fieldLimit)) fieldLimit = 0;
    return;
  }
  size_t count = std::min(length, fieldLimit - value.size());
  if (count < length) {
    // Keep one UTF-8 prefix regardless of how the network split the response.
    while (count && (static_cast<unsigned char>(data[count]) & 0xC0) == 0x80) --count;
    fieldLimit = 0;
  }
  value.append(data, count);
}

void FeedParser::end(const char* name) {
  if (itemDepth != 0 && depth == itemDepth) {
    finishItem();
    itemDepth = 0;
  } else if (field != Field::None && depth == fieldDepth) {
    switch (field) {
      case Field::FeedTitle:
        feedTitle = plainLine(value);
        break;
      case Field::Id:
        item.id = address(value);
        break;
      case Field::Title:
        item.title = plainLine(value);
        break;
      case Field::Link:
        if (item.link.empty()) item.link = address(value);
        break;
      case Field::Date:
        if (item.date == 0) item.date = parseFeedDate(value);
        break;
      case Field::Updated:
        updated = value;
        break;
      case Field::Author:
        if (item.author.empty()) item.author = plainLine(value);
        break;
      case Field::Summary:
        if (summary.empty()) summary = std::move(value);
        break;
      case Field::Content:
        if (value.size() > content.size()) content = std::move(value);
        break;
      case Field::None:
        break;
    }
    value.clear();
    field = Field::None;
    markup = escaped = false;
  } else if (markup) {
    tag(xmlLocalName(name), true);
  }
  --depth;
}

void FeedParser::finishItem() {
  if (item.date == 0) item.date = parseFeedDate(updated);
  item.html = content.empty() ? std::move(summary) : std::move(content);
  summary.clear();
  content.clear();
  if (item.title.empty()) {
    // Microblogs have no titles; the first words stand in.
    item.title = plainLine(item.html.substr(0, 400));
    if (item.title.size() > 90) {
      size_t cut = item.title.rfind(' ', 90);
      if (cut == std::string::npos || cut < 40) cut = 90;
      while (cut > 0 && (static_cast<unsigned char>(item.title[cut]) & 0xC0) == 0x80) --cut;
      item.title.resize(cut);
      item.title += "…";
    }
  }
  if (item.title.empty() && item.html.empty() && item.epubUrl.empty()) return;
  if (item.id.empty()) {
    if (!item.link.empty())
      item.id = item.link;
    else if (!item.epubUrl.empty())
      item.id = item.epubUrl;
    else {
      item.id = item.title + std::to_string(item.date);
      // The generated title may show only the first few words of an undated post.
      if (!item.date && !item.html.empty()) {
        item.bodyId = true;
        item.id += ":" + std::to_string(hashOf(item.html));
      }
    }
  }
  if (!onItem(std::move(item))) {
    stopped = true;
    XML_StopParser(parser, XML_FALSE);
  }
}

}  // namespace news
