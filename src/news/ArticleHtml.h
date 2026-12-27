#pragma once

#include <string>

namespace news {

// Escapes text for XML and drops bytes that XML does not allow.
void appendXmlText(std::string& out, const char* text, size_t length);

// Any web HTML in, well-formed XHTML body out. Text only: pictures, media and scripts are dropped.
std::string articleBody(const std::string& html);

// One line of text without tags, for titles.
std::string plainLine(const std::string& html);

}  // namespace news
