#include "TextSearch.h"

#include <Logging.h>
#include <Utf8.h>
#include <XmlParserUtils.h>

#include <algorithm>
#include <cstring>

#include "VisibleTextUtils.h"
#include "htmlEntities.h"

namespace {

constexpr size_t BEFORE_BYTES = 40;
constexpr size_t AFTER_CODEPOINTS = 70;
constexpr char ELLIPSIS[] = "\xE2\x80\xA6";

bool isSpace(const uint32_t cp) {
  return cp == ' ' || (cp >= '\t' && cp <= '\r') || cp == 0xA0 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x202F ||
         cp == 0x3000;
}

// Takes up no room on the page: soft hyphens, joiners, byte order marks.
bool isInvisible(const uint32_t cp) {
  return cp == 0xAD || (cp >= 0x200B && cp <= 0x200F) || cp == 0x2060 || cp == 0xFEFF;
}

// What a letter counts as when comparing. `second` is set for letters that spell as two.
uint32_t fold(uint32_t cp, uint32_t& second) {
  second = 0;
  if (cp < 0x80) return cp >= 'A' && cp <= 'Z' ? cp + 0x20 : cp;
  switch (cp) {
    case 0x2018:
    case 0x2019:
    case 0x201B:
    case 0x2032:
      return '\'';
    case 0x201C:
    case 0x201D:
    case 0x201E:
    case 0xAB:
    case 0xBB:
      return '"';
    case 0x2010:
    case 0x2011:
    case 0x2012:
    case 0x2013:
    case 0x2014:
    case 0x2015:
      return '-';
    case 0xC6:
    case 0xE6:
      second = 'e';
      return 'a';
    case 0x152:
    case 0x153:
      second = 'e';
      return 'o';
    case 0xDF:
    case 0x1E9E:
      second = 's';
      return 's';
    case 0xD8:
    case 0xF8:
      return 'o';
    case 0x141:
    case 0x142:
      return 'l';
    default:
      break;
  }
  // utf8DecomposedBase() scans its table, so only ask about the scripts it holds.
  if ((cp >= 0xC0 && cp <= 0x24F) || (cp >= 0x370 && cp <= 0x4FF) || (cp >= 0x1E00 && cp <= 0x1FFF)) {
    for (int i = 0; i < 4; ++i) {
      const uint32_t base = utf8DecomposedBase(cp);
      if (!base) break;
      cp = base;
    }
  }
  return utf8ToLower(cp);
}

// Elements that sit inside a line. Any other one ends the word before it.
bool isInline(const std::string_view name) {
  static constexpr std::string_view NAMES[] = {
      "a",    "abbr", "b",  "bdi",  "bdo", "big",  "cite",  "code", "del",    "dfn", "em",  "font", "i", "ins", "kbd",
      "mark", "q",    "rb", "ruby", "s",   "samp", "small", "span", "strong", "sub", "sup", "tt",   "u", "var", "wbr"};
  return std::any_of(std::begin(NAMES), std::end(NAMES),
                     [name](const std::string_view tag) { return VisibleTextUtils::equalsTag(name, tag); });
}

}  // namespace

std::string TextSearch::phrase(const std::string_view selected) {
  const auto isMark = [](const uint32_t cp) {
    return cp < 0x80 ? !isalnum(static_cast<int>(cp))
                     : isSpace(cp) || isInvisible(cp) || cp == 0xAB || cp == 0xBB || (cp >= 0x2010 && cp <= 0x205E) ||
                           (cp >= 0x3000 && cp <= 0x301F);
  };
  const std::string text(selected);
  const auto* at = reinterpret_cast<const unsigned char*>(text.c_str());
  std::string result;
  size_t end = 0;
  size_t count = 0;
  while (count < MAX_QUERY) {
    const uint32_t cp = utf8NextCodepoint(&at);
    if (cp == 0) break;
    if (result.empty() && isMark(cp)) continue;
    utf8AppendCodepoint(cp == '\n' ? ' ' : cp, result);
    ++count;
    if (!isMark(cp)) end = result.size();
  }
  result.resize(end);
  return result;
}

TextSearch::TextSearch(const std::string_view text, std::function<bool(Match&&)> found) : found(std::move(found)) {
  const std::string copy(text);
  const auto* at = reinterpret_cast<const unsigned char*>(copy.c_str());
  while (const uint32_t cp = utf8NextCodepoint(&at)) {
    if (query.size() >= MAX_QUERY) break;
    if (isInvisible(cp) || utf8IsCombiningMark(cp)) continue;
    if (isSpace(cp)) {
      if (!query.empty() && query.back() != ' ') query.push_back(' ');
      continue;
    }
    uint32_t second;
    query.push_back(fold(cp, second));
    if (second) query.push_back(second);
  }
  while (!query.empty() && query.back() == ' ') query.pop_back();
  recent.resize(query.size());

  parser = XML_ParserCreate(nullptr);
  if (!parser) {
    LOG_ERR("FIND", "OOM: parser");
    return;
  }
  XML_SetUserData(parser, this);
  XML_SetElementHandler(parser, startElement, endElement);
  XML_SetCharacterDataHandler(parser, characters);
  XML_SetDefaultHandlerExpand(parser, entity);
}

TextSearch::~TextSearch() { destroyXmlParser(parser); }

size_t TextSearch::write(const uint8_t* data, const size_t size) {
  if (!ready() || stopped || malformed) return 0;
  if (XML_Parse(parser, reinterpret_cast<const char*>(data), static_cast<int>(size), XML_FALSE) == XML_STATUS_ERROR &&
      !stopped) {
    LOG_ERR("FIND", "Parse error: %s", XML_ErrorString(XML_GetErrorCode(parser)));
    malformed = true;
  }
  return stopped || malformed ? 0 : size;
}

bool TextSearch::finish() {
  if (ready() && !stopped && !malformed && XML_Parse(parser, "", 0, XML_TRUE) == XML_STATUS_ERROR && !stopped) {
    malformed = true;
  }
  report();
  return !malformed;
}

void XMLCALL TextSearch::startElement(void* data, const XML_Char* name, const XML_Char**) {
  auto& self = *static_cast<TextSearch*>(data);
  if (VisibleTextUtils::equalsTag(name, "body")) self.insideBody = true;
  if (self.insideBody && (self.hiddenDepth > 0 || VisibleTextUtils::isNonVisibleElement(name))) ++self.hiddenDepth;
  if (!isInline(name)) self.addSpace(self.offset);
}

void XMLCALL TextSearch::endElement(void* data, const XML_Char* name) {
  auto& self = *static_cast<TextSearch*>(data);
  if (self.hiddenDepth > 0) --self.hiddenDepth;
  if (VisibleTextUtils::equalsTag(name, "body")) self.insideBody = false;
  if (!isInline(name)) self.addSpace(self.offset);
}

void XMLCALL TextSearch::characters(void* data, const XML_Char* text, const int length) {
  static_cast<TextSearch*>(data)->addText(text, static_cast<size_t>(length));
}

void XMLCALL TextSearch::entity(void* data, const XML_Char* text, const int length) {
  if (length < 3 || text[0] != '&' || text[length - 1] != ';') return;
  const char* value = lookupHtmlEntity(text, static_cast<size_t>(length));
  // An unknown entity shows as it is written.
  static_cast<TextSearch*>(data)->addText(value ? value : text, value ? strlen(value) : static_cast<size_t>(length));
}

void TextSearch::addText(const char* text, const size_t length) {
  if (!insideBody || hiddenDepth > 0 || stopped) return;
  const auto* at = reinterpret_cast<const unsigned char*>(text);
  const auto* end = at + length;
  while (at < end && !stopped) {
    const uint32_t cp = utf8NextCodepoint(&at);
    addCodepoint(cp, offset++);
  }
}

void TextSearch::addCodepoint(const uint32_t cp, const uint32_t at) {
  if (isInvisible(cp)) return;
  if (isSpace(cp)) return addSpace(at);
  lastWasSpace = false;
  if (waiting) {
    utf8AppendCodepoint(cp, pending.snippet);
    if (++after >= AFTER_CODEPOINTS) {
      pending.snippet += ELLIPSIS;
      report();
      if (stopped) return;
    }
  }
  utf8AppendCodepoint(cp, before);
  if (utf8IsCombiningMark(cp)) return;
  uint32_t second;
  const uint32_t first = fold(cp, second);
  addLetter(first, at);
  if (second && !stopped) addLetter(second, at);
}

void TextSearch::addSpace(const uint32_t at) {
  if (lastWasSpace || stopped) return;
  lastWasSpace = true;
  if (waiting) {
    pending.snippet += ' ';
    ++after;
  }
  before += ' ';
  addLetter(' ', at);
}

void TextSearch::addLetter(const uint32_t folded, const uint32_t at) {
  const size_t size = query.size();
  recent[seen++ % size] = {folded, at};
  // Keep only the words that can still lead up to a match.
  if (before.size() > 512) before.erase(0, before.size() - 384);
  if (folded != query.back() || seen < size) return;
  for (size_t i = 0; i < size; ++i) {
    if (recent[(seen + i) % size].folded != query[i]) return;
  }

  report();
  if (stopped) return;
  pending.start = recent[seen % size].offset;
  pending.end = at + 1;
  // A match never overlaps the one before it.
  seen = 0;

  // The match itself is at the end of `before`; its bytes are found by walking back over it.
  size_t from = before.size();
  size_t letters = pending.end - pending.start;
  const auto back = [this, &from] {
    do --from;
    while (from > 0 && (static_cast<uint8_t>(before[from]) & 0xC0) == 0x80);
  };
  while (from > 0 && letters-- > 0) back();
  const size_t match = from;
  while (from > 0 && match - from < BEFORE_BYTES) back();
  // Start at a word.
  if (from > 0) {
    const size_t space = before.find(' ', from);
    if (space < match) from = space + 1;
  } else if (before[0] == ' ') {
    from = 1;
  }
  pending.snippet = (from > 1 ? ELLIPSIS : "") + before.substr(from);
  waiting = true;
  after = 0;
}

void TextSearch::report() {
  if (!waiting) return;
  waiting = false;
  while (!pending.snippet.empty() && pending.snippet.back() == ' ') pending.snippet.pop_back();
  if (!found(std::move(pending))) {
    stopped = true;
    XML_StopParser(parser, XML_FALSE);
  }
  pending = {};
}
