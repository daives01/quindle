#pragma once

#include <FsHelpers.h>

#include <string>

namespace epub {
inline std::string resolveHref(const std::string& source, const std::string& href, std::string& anchor) {
  const auto hash = href.find('#');
  anchor = hash == std::string::npos ? "" : FsHelpers::decodeUriEscapes(href.substr(hash + 1));
  if (hash == 0) return source;
  auto path = FsHelpers::decodeUriEscapes(href.substr(0, hash));
  if (path.empty()) return {};
  if (path.front() != '/') path.insert(0, source, 0, source.rfind('/') + 1);
  return FsHelpers::normalisePath(path);
}
}  // namespace epub
