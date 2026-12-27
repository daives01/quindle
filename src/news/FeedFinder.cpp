#include "FeedFinder.h"

#include <strings.h>

#include <algorithm>
#include <cctype>
#include <cstring>

#include "ArticleHtml.h"
#include "util/HtmlToPlainText.h"

namespace news {
namespace {

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](const unsigned char c) { return tolower(c); });
  return text;
}

std::string trimmed(std::string text) {
  while (!text.empty() && isspace(static_cast<unsigned char>(text.back()))) text.pop_back();
  size_t start = 0;
  while (start < text.size() && isspace(static_cast<unsigned char>(text[start]))) ++start;
  return text.substr(start);
}

// Host without user, port and path.
std::string hostOf(const std::string& address) {
  const size_t scheme = address.find("://");
  const size_t start = scheme == std::string::npos ? 0 : scheme + 3;
  std::string host = address.substr(start, address.find_first_of("/?#", start) - start);
  const size_t user = host.rfind('@');
  if (user != std::string::npos) host.erase(0, user + 1);
  const size_t port = host.rfind(':');
  if (port != std::string::npos && host.find(']') == std::string::npos) host.resize(port);
  return lower(host);
}

bool onHomeNetwork(const std::string& address) {
  const std::string host = hostOf(address);
  if (host.find('.') == std::string::npos) return true;
  for (const char* suffix : {".local", ".lan", ".home", ".internal", ".arpa"}) {
    const size_t length = strlen(suffix);
    if (host.size() > length && host.compare(host.size() - length, length, suffix) == 0) return true;
  }
  return std::all_of(host.begin(), host.end(), [](const char c) { return c == '.' || (c >= '0' && c <= '9'); });
}

// The value of an attribute between `pos` and `end` of a tag, entities decoded.
std::string attribute(const std::string& html, size_t pos, const size_t end, const char* wanted) {
  while (pos < end && !isspace(static_cast<unsigned char>(html[pos]))) ++pos;  // the tag's name
  while (pos < end) {
    while (pos < end && (isspace(static_cast<unsigned char>(html[pos])) || html[pos] == '/')) ++pos;
    const size_t nameStart = pos;
    while (pos < end && html[pos] != '=' && html[pos] != '/' && !isspace(static_cast<unsigned char>(html[pos]))) ++pos;
    const std::string name = html.substr(nameStart, pos - nameStart);
    while (pos < end && isspace(static_cast<unsigned char>(html[pos]))) ++pos;
    std::string value;
    if (pos < end && html[pos] == '=') {
      ++pos;
      while (pos < end && isspace(static_cast<unsigned char>(html[pos]))) ++pos;
      if (pos < end && (html[pos] == '"' || html[pos] == '\'')) {
        const char quote = html[pos++];
        const size_t start = pos;
        while (pos < end && html[pos] != quote) ++pos;
        value = html.substr(start, pos - start);
        ++pos;
      } else {
        const size_t start = pos;
        while (pos < end && !isspace(static_cast<unsigned char>(html[pos]))) ++pos;
        value = html.substr(start, pos - start);
      }
    } else if (pos == nameStart) {
      ++pos;
    }
    if (strcasecmp(name.c_str(), wanted) == 0) return plainLine(value);
  }
  return {};
}

template <typename Visit>
void eachTag(const std::string& html, const char* name, Visit visit) {
  const size_t length = strlen(name);
  for (size_t pos = html.find('<'); pos != std::string::npos; pos = html.find('<', pos + 1)) {
    if (!htmlTagStart(html, pos)) continue;
    const size_t end = htmlTagEnd(html, pos, html.size());
    if (end == std::string::npos) continue;
    if (strncasecmp(html.c_str() + pos + 1, name, length) == 0 &&
        !isalnum(static_cast<unsigned char>(html[pos + 1 + length]))) {
      visit(pos + 1, end);
    }
    pos = end;
  }
}

void addOnce(std::vector<FeedLink>& links, FeedLink&& link) {
  const bool known = std::any_of(links.begin(), links.end(), [&](const FeedLink& l) { return l.url == link.url; });
  if (!known) links.push_back(std::move(link));
}

}  // namespace

std::vector<std::string> addressesFor(const std::string& typed) {
  std::string address = trimmed(typed);
  if (strncasecmp(address.c_str(), "feed://", 7) == 0) {
    address.erase(0, 7);
  } else if (strncasecmp(address.c_str(), "feed:", 5) == 0) {
    address.erase(0, 5);
  }
  if (address.empty() || address.find(' ') != std::string::npos) return {};
  const size_t scheme = address.find("://");
  if (scheme != std::string::npos) {
    const std::string name = lower(address.substr(0, scheme));
    if (name != "http" && name != "https") return {};
    if (scheme + 3 >= address.size()) return {};
    return {name + address.substr(scheme)};
  }
  if (hostOf(address).empty()) return {};
  if (onHomeNetwork(address)) return {"http://" + address, "https://" + address};
  return {"https://" + address, "http://" + address};
}

std::string resolveLink(const std::string& base, const std::string& raw) {
  const std::string link = trimmed(raw);
  const size_t colon = link.find(':');
  if (colon != std::string::npos && colon < link.find_first_of("/?#")) return link;
  const size_t scheme = base.find("://");
  if (scheme == std::string::npos) return link;
  if (link.compare(0, 2, "//") == 0) return base.substr(0, scheme + 1) + link;
  const std::string page = base.substr(0, base.find_first_of("?#"));
  if (link.empty()) return page;
  const size_t hostEnd = page.find('/', scheme + 3);
  const std::string origin = page.substr(0, hostEnd);
  if (link[0] == '/') return origin + link;
  if (link[0] == '?') return page + link;
  std::string folder = hostEnd == std::string::npos ? origin + "/" : page.substr(0, page.rfind('/') + 1);
  std::string rest = link;
  while (true) {
    if (rest.compare(0, 2, "./") == 0) {
      rest.erase(0, 2);
    } else if (rest.compare(0, 3, "../") == 0) {
      rest.erase(0, 3);
      if (folder.size() > origin.size() + 1) folder.resize(folder.rfind('/', folder.size() - 2) + 1);
    } else {
      return folder + rest;
    }
  }
}

std::vector<FeedLink> feedsInPage(const std::string& html, const std::string& pageUrl) {
  std::vector<FeedLink> links;
  eachTag(html, "link", [&](const size_t start, const size_t end) {
    const std::string rel = " " + lower(attribute(html, start, end, "rel")) + " ";
    if (rel.find(" alternate ") == std::string::npos) return;
    const std::string type = lower(attribute(html, start, end, "type"));
    if (type.find("application/rss+xml") != 0 && type.find("application/atom+xml") != 0) return;
    const std::string href = attribute(html, start, end, "href");
    if (href.empty()) return;
    addOnce(links, {attribute(html, start, end, "title"), resolveLink(pageUrl, href)});
  });
  return links;
}

std::string siteName(const std::string& url) {
  std::string host = hostOf(url);
  if (host.compare(0, 4, "www.") == 0) host.erase(0, 4);
  return host;
}

}  // namespace news
