#pragma once

#include <string>
#include <vector>

namespace news {

struct FeedLink {
  std::string title;
  std::string url;
};

// The addresses to try for something typed by hand, in order. Names and numbers
// on the home network have no certificate, so those start with http.
std::vector<std::string> addressesFor(const std::string& typed);

// `link` as found in the page at `base`, made absolute.
std::string resolveLink(const std::string& base, const std::string& link);

// The feeds a web page says it has.
std::vector<FeedLink> feedsInPage(const std::string& html, const std::string& pageUrl);

// "theverge.com" from "https://www.theverge.com/rss", for a feed without a title.
std::string siteName(const std::string& url);

}  // namespace news
