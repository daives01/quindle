#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace news {

struct Article {
  std::string title;
  std::string source;  // shown as the author
  std::string byline;  // under the title: writer and date
  std::string body;    // from articleBody()
};

using ByteSink = std::function<bool(const void* data, size_t length)>;

// Writes a one-chapter EPUB, start to end without seeking.
bool writeArticleEpub(const Article& article, uint32_t id, const ByteSink& sink);

}  // namespace news
