#pragma once

#include <string>
#include <string_view>

namespace news {

// Escapes text for XML and drops bytes that XML does not allow.
// Returns false if the next character would exceed the output limit.
bool appendXmlText(std::string& out, const char* text, size_t length, size_t limit = std::string::npos);

// Any web HTML in, well-formed XHTML body out. Text only: pictures, media and scripts are dropped.
std::string articleBody(std::string_view html);

// One line of text without tags, for titles.
std::string plainLine(const std::string& html);

}  // namespace news
