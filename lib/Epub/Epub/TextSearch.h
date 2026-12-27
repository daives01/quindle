#pragma once

#include <Print.h>
#include <expat.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

// Finds a phrase in one chapter, written to it as XHTML. Case, accents, line breaks and the style
// of quotes and dashes do not matter. Offsets count visible codepoints the way the page layout does
// (ChapterHtmlSlimParser::characterData), so Section::getPageForVisibleTextOffset() takes them.
class TextSearch final : public Print {
 public:
  struct Match {
    uint32_t start = 0;
    uint32_t end = 0;     // one past the last codepoint
    std::string snippet;  // the match with some text around it, on one line
  };

  static constexpr size_t MAX_QUERY = 64;  // codepoints

  // What to search for when text is selected: without the punctuation around it, and no longer
  // than a query may be.
  static std::string phrase(std::string_view selected);

  // `found` returns false to end the search.
  TextSearch(std::string_view query, std::function<bool(Match&&)> found);
  ~TextSearch() override;
  TextSearch(const TextSearch&) = delete;
  TextSearch& operator=(const TextSearch&) = delete;

  // False when nothing in the query can be searched for, or without memory.
  bool ready() const { return parser && !query.empty(); }
  // Reports a match still waiting for the text after it. False when the chapter was malformed;
  // matches before the fault have been reported.
  bool finish();

  size_t write(uint8_t c) override { return write(&c, 1); }
  // Less than `size` once the search has ended.
  size_t write(const uint8_t* data, size_t size) override;

 private:
  struct Letter {
    uint32_t folded = 0;
    uint32_t offset = 0;
  };

  static void XMLCALL startElement(void* self, const XML_Char* name, const XML_Char** attributes);
  static void XMLCALL endElement(void* self, const XML_Char* name);
  static void XMLCALL characters(void* self, const XML_Char* text, int length);
  static void XMLCALL entity(void* self, const XML_Char* text, int length);

  void addText(const char* text, size_t length);
  void addCodepoint(uint32_t cp, uint32_t at);
  void addLetter(uint32_t folded, uint32_t at);
  void addSpace(uint32_t at);
  void report();

  XML_Parser parser = nullptr;
  std::function<bool(Match&&)> found;
  std::vector<uint32_t> query;
  std::vector<Letter> recent;  // the last query.size() letters, a ring
  size_t seen = 0;             // letters since the last break in the text
  uint32_t offset = 0;
  int hiddenDepth = 0;
  bool insideBody = false;
  bool stopped = false;
  bool malformed = false;
  bool lastWasSpace = true;

  std::string before;  // text leading up to here
  Match pending;
  bool waiting = false;  // `pending` still takes the text after it
  size_t after = 0;
};
