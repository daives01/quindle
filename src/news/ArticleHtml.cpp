#include "ArticleHtml.h"

#include <Epub/htmlEntities.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

#include "util/HtmlToPlainText.h"

namespace news {
namespace {

constexpr size_t MAX_DEPTH = 24;

enum class Kind : uint8_t { Inline, Text, Container, Item, Break, Void, Skip, Ignore };

struct Tag {
  const char* name;
  Kind kind;
  const char* as;
};

// Skip drops the element with everything in it. Break ends a paragraph. Tags not listed are ignored.
constexpr Tag TAGS[] = {
    {"p", Kind::Text, "p"},
    {"h1", Kind::Text, "h2"},
    {"h2", Kind::Text, "h2"},
    {"h3", Kind::Text, "h3"},
    {"h4", Kind::Text, "h4"},
    {"h5", Kind::Text, "h4"},
    {"h6", Kind::Text, "h4"},
    {"pre", Kind::Text, "pre"},
    {"em", Kind::Inline, "em"},
    {"i", Kind::Inline, "em"},
    {"cite", Kind::Inline, "em"},
    {"strong", Kind::Inline, "strong"},
    {"b", Kind::Inline, "strong"},
    {"code", Kind::Inline, "code"},
    {"sup", Kind::Inline, "sup"},
    {"sub", Kind::Inline, "sub"},
    {"blockquote", Kind::Container, "blockquote"},
    {"ul", Kind::Container, "ul"},
    {"ol", Kind::Container, "ol"},
    {"li", Kind::Item, "li"},
    {"br", Kind::Void, "br"},
    {"hr", Kind::Void, "hr"},
    {"div", Kind::Break, ""},
    {"section", Kind::Break, ""},
    {"article", Kind::Break, ""},
    {"header", Kind::Break, ""},
    {"footer", Kind::Break, ""},
    {"aside", Kind::Break, ""},
    {"main", Kind::Break, ""},
    {"figure", Kind::Break, ""},
    {"table", Kind::Break, ""},
    {"tr", Kind::Break, ""},
    {"dl", Kind::Break, ""},
    {"dt", Kind::Break, ""},
    {"dd", Kind::Break, ""},
    {"address", Kind::Break, ""},
    {"details", Kind::Break, ""},
    {"summary", Kind::Break, ""},
    {"script", Kind::Skip, ""},
    {"style", Kind::Skip, ""},
    {"head", Kind::Skip, ""},
    {"iframe", Kind::Skip, ""},
    {"svg", Kind::Skip, ""},
    {"noscript", Kind::Skip, ""},
    {"video", Kind::Skip, ""},
    {"audio", Kind::Skip, ""},
    {"object", Kind::Skip, ""},
    {"button", Kind::Skip, ""},
    {"form", Kind::Skip, ""},
    {"select", Kind::Skip, ""},
    {"textarea", Kind::Skip, ""},
    {"template", Kind::Skip, ""},
    {"figcaption", Kind::Skip, ""},
};

const Tag* findTag(const std::string& name) {
  const auto* found = std::find_if(std::begin(TAGS), std::end(TAGS), [&](const Tag& tag) { return name == tag.name; });
  return found == std::end(TAGS) ? nullptr : found;
}

bool isSpace(const char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }

void appendCodepoint(std::string& out, const uint32_t cp) {
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

// The entity at html[pos] as text, and its length. Zero when it is just an ampersand.
size_t decodeEntity(const std::string_view html, const size_t pos, std::string& text) {
  const size_t length = htmlEntityLength(html, pos);
  if (length == 0) return 0;
  text.clear();
  if (html[pos + 1] != '#') {
    const char* value = lookupHtmlEntity(html.data() + pos, length);
    if (!value) {
      if (html.compare(pos, length, "&apos;") != 0) return 0;
      value = "'";
    }
    text = value;
    return length;
  }
  const bool hex = html[pos + 2] == 'x' || html[pos + 2] == 'X';
  const char* digits = html.data() + pos + (hex ? 3 : 2);
  const char* end = html.data() + pos + length - 1;
  uint32_t value;
  const auto parsed = std::from_chars(digits, end, value, hex ? 16 : 10);
  if (parsed.ec != std::errc{} || parsed.ptr != end) return 0;
  const bool allowed =
      value >= 0x20 && value <= 0x10FFFF && (value < 0xD800 || value > 0xDFFF) && value != 0xFFFE && value != 0xFFFF;
  if (allowed) appendCodepoint(text, static_cast<uint32_t>(value));
  if (value == '\n' || value == '\t') text = " ";
  return length;
}

class Builder {
 public:
  void text(const char* s, const size_t length) {
    if (inPre()) {
      if (length == 0) return;
      appendXmlText(out, s, length);
      lastBreak = std::string::npos;
      markFilled();
      return;
    }
    size_t i = 0;
    while (i < length) {
      if (isSpace(s[i])) {
        spacePending = true;
        ++i;
        continue;
      }
      size_t end = i;
      while (end < length && !isSpace(s[end])) ++end;
      startText();
      if (spacePending && !atLineStart) out += ' ';
      spacePending = atLineStart = false;
      appendXmlText(out, s + i, end - i);
      lastBreak = std::string::npos;
      markFilled();
      i = end;
    }
  }

  void open(const Tag& tag) {
    switch (tag.kind) {
      case Kind::Inline:
        if (inPre() && strcmp(tag.as, "code") == 0) return;
        startText();
        // The space goes before the tag, or it would be lost with it.
        flushSpace();
        push(tag);
        break;
      case Kind::Text:
        endText();
        push(tag);
        break;
      case Kind::Container:
        endText();
        push(tag);
        break;
      case Kind::Item: {
        endText();
        const int list = findList();
        if (list < 0) return;
        popTo(static_cast<size_t>(list) + 1);
        push(tag);
        break;
      }
      case Kind::Void:
        if (strcmp(tag.as, "br") == 0) {
          lineBreak();
        } else {
          endText();
          out += "<hr/>";
          markFilled();
        }
        break;
      default:
        endText();
        break;
    }
  }

  void close(const Tag& tag) {
    if (tag.kind == Kind::Break) return endText();
    if (tag.kind == Kind::Void) return;
    for (size_t i = stack.size(); i-- > 0;) {
      if (stack[i].tag == &tag || strcmp(stack[i].tag->as, tag.as) == 0) return popTo(i);
      // A stray inline end tag must not close the paragraph around it.
      if (tag.kind == Kind::Inline && stack[i].tag->kind != Kind::Inline) return;
    }
  }

  std::string finish() {
    popTo(0);
    return std::move(out);
  }

 private:
  struct Open {
    const Tag* tag;
    size_t start;
    bool filled;
  };

  bool inPre() const {
    return std::any_of(stack.begin(), stack.end(), [](const Open& e) { return strcmp(e.tag->as, "pre") == 0; });
  }

  void markFilled() {
    for (Open& entry : stack) entry.filled = true;
  }

  void push(const Tag& tag) {
    if (stack.size() >= MAX_DEPTH) return;
    stack.push_back({&tag, out.size(), false});
    out += '<';
    out += tag.as;
    out += '>';
    if (tag.kind != Kind::Inline) {
      atLineStart = true;
      spacePending = false;
      lastBreak = std::string::npos;
    }
  }

  // An element without text leaves nothing behind.
  void popTo(const size_t depth) {
    while (stack.size() > depth) {
      const Open entry = stack.back();
      stack.pop_back();
      if (!entry.filled) {
        out.resize(entry.start);
      } else {
        out += "</";
        out += entry.tag->as;
        out += '>';
      }
      if (entry.tag->kind != Kind::Inline) {
        atLineStart = true;
        spacePending = false;
      }
      lastBreak = std::string::npos;
    }
  }

  // Text outside a paragraph starts one, except directly in a list item.
  void startText() {
    for (const Open& entry : stack) {
      if (entry.tag->kind == Kind::Text || entry.tag->kind == Kind::Item) return;
    }
    if (stack.size() < MAX_DEPTH) push(TAGS[0]);
  }

  void flushSpace() {
    if (spacePending && !atLineStart) {
      out += ' ';
      atLineStart = true;  // no second space inside the tag
    }
    spacePending = false;
  }

  void endText() {
    for (size_t i = 0; i < stack.size(); ++i) {
      if (stack[i].tag->kind == Kind::Text || stack[i].tag->kind == Kind::Inline) return popTo(i);
    }
    atLineStart = true;
    spacePending = false;
  }

  int findList() const {
    for (size_t i = stack.size(); i-- > 0;) {
      const char* name = stack[i].tag->as;
      if (strcmp(name, "ul") == 0 || strcmp(name, "ol") == 0) return static_cast<int>(i);
    }
    return -1;
  }

  // Two line breaks in a row are how old pages write a new paragraph.
  void lineBreak() {
    if (inPre()) {
      out += '\n';
      return;
    }
    if (lastBreak == out.size()) {
      out.resize(out.size() - strlen("<br/>"));
      lastBreak = std::string::npos;
      endText();
      return;
    }
    if (atLineStart) return;
    out += "<br/>";
    lastBreak = out.size();
    atLineStart = true;
    spacePending = false;
  }

  std::string out;
  std::vector<Open> stack;
  size_t lastBreak = std::string::npos;
  bool atLineStart = true;
  bool spacePending = false;
};

std::string tagName(const std::string_view html, size_t pos) {
  std::string name;
  while (pos < html.size() && isalnum(static_cast<unsigned char>(html[pos])) && name.size() < 12) {
    name += static_cast<char>(tolower(static_cast<unsigned char>(html[pos++])));
  }
  return name;
}

// Just past the end tag that closes `name`, or the end of the text.
size_t skipElement(const std::string_view html, size_t pos, const std::string& name) {
  while ((pos = html.find("</", pos)) != std::string::npos) {
    if (tagName(html, pos + 2) == name) {
      const size_t end = html.find('>', pos);
      return end == std::string::npos ? html.size() : end + 1;
    }
    pos += 2;
  }
  return html.size();
}

}  // namespace

bool appendXmlText(std::string& out, const char* text, const size_t length, const size_t limit) {
  for (size_t i = 0; i < length; ++i) {
    const unsigned char c = text[i];
    std::string_view escaped;
    switch (c) {
      case '&':
        escaped = "&amp;";
        break;
      case '<':
        escaped = "&lt;";
        break;
      case '>':
        escaped = "&gt;";
        break;
      case '"':
        escaped = "&quot;";
        break;
      default:
        if (c < 0x20 && c != '\n' && c != '\t') continue;
        if (out.size() >= limit) return false;
        if (c >= 0xC0 && limit - out.size() < (c < 0xE0 ? 2u : c < 0xF0 ? 3u : 4u)) return false;
        out += static_cast<char>(c);
        continue;
    }
    if (out.size() + escaped.size() > limit) return false;
    out += escaped;
  }
  return true;
}

std::string articleBody(const std::string_view html) {
  Builder builder;
  std::string decoded;
  size_t pos = 0;
  while (pos < html.size()) {
    if (html[pos] == '<' && html.compare(pos, 9, "<![CDATA[") == 0) {
      pos += 9;
      continue;
    }
    if (html[pos] == '<' && htmlTagStart(html, pos)) {
      const size_t end = htmlTagEnd(html, pos, html.size());
      if (end == std::string::npos) {
        // A comment or tag that never ends: nothing after it can be trusted to be text.
        break;
      }
      const bool closing = html[pos + 1] == '/';
      const std::string name = tagName(html, pos + (closing ? 2 : 1));
      const Tag* tag = findTag(name);
      const bool selfClosed = html[end - 1] == '/';
      pos = end + 1;
      if (!tag) continue;
      if (tag->kind == Kind::Skip) {
        if (!closing && !selfClosed) pos = skipElement(html, pos, name);
      } else if (closing) {
        builder.close(*tag);
      } else {
        builder.open(*tag);
      }
      continue;
    }
    if (html[pos] == '&') {
      const size_t length = decodeEntity(html, pos, decoded);
      if (length > 0) {
        builder.text(decoded.data(), decoded.size());
        pos += length;
      } else {
        builder.text("&", 1);
        ++pos;
      }
      continue;
    }
    size_t end = html.find_first_of("<&", pos + 1);
    if (end == std::string::npos) end = html.size();
    builder.text(html.data() + pos, end - pos);
    pos = end;
  }
  return builder.finish();
}

std::string plainLine(const std::string& html) {
  const std::string text = htmlToPlainText(html, ' ');
  std::string line;
  line.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    const bool nbsp = text.compare(i, 2, "\xC2\xA0") == 0;
    if (nbsp) ++i;
    if (nbsp || isSpace(text[i])) {
      if (!line.empty() && line.back() != ' ') line += ' ';
    } else if (static_cast<unsigned char>(text[i]) >= 0x20) {
      line += text[i];
    }
  }
  while (!line.empty() && line.back() == ' ') line.pop_back();
  return line;
}

}  // namespace news
