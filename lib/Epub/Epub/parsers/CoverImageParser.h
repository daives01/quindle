#pragma once

#include <Print.h>
#include <XmlParserUtils.h>

#include "Epub/Href.h"

class CoverImageParser final : public Print {
  XML_Parser parser = XML_ParserCreate(nullptr);
  size_t remaining = 1024 * 1024;

  static void XMLCALL start(void* data, const XML_Char* name, const XML_Char** attrs) {
    auto& self = *static_cast<CoverImageParser*>(data);
    const bool svg = xmlLocalNameEquals(name, "image");
    if (!svg && !xmlLocalNameEquals(name, "img")) return;
    for (size_t i = 0; attrs[i]; i += 2) {
      if (!xmlLocalNameEquals(attrs[i], svg ? "href" : "src")) continue;
      const std::string_view ref(attrs[i + 1]);
      if (ref.empty() || ref.size() > 4096 || ref.find(':') != ref.npos || ref.substr(0, 2) == "//") continue;
      std::string fragment;
      auto path = epub::resolveHref(self.source, attrs[i + 1], fragment);
      const std::string_view file(path);
      if (FsHelpers::hasPngExtension(file) || FsHelpers::hasJpgExtension(file) || FsHelpers::hasGifExtension(file)) {
        self.image = std::move(path);
        XML_StopParser(self.parser, XML_FALSE);
        return;
      }
    }
  }

  const std::string& source;
  std::string image;

 public:
  explicit CoverImageParser(const std::string& source) : source(source) {
    if (!parser) return;
    XML_SetUserData(parser, this);
    XML_SetStartElementHandler(parser, start);
    XML_SetDefaultHandlerExpand(parser, [](void*, const XML_Char*, int) {});
  }
  ~CoverImageParser() override { destroyXmlParser(parser); }

  std::string finish() {
    if (parser && image.empty()) XML_Parse(parser, nullptr, 0, XML_TRUE);
    return std::move(image);
  }

  size_t write(uint8_t byte) override { return write(&byte, 1); }
  size_t write(const uint8_t* data, size_t size) override {
    if (!parser || size > remaining) return 0;
    remaining -= size;
    return XML_Parse(parser, reinterpret_cast<const char*>(data), static_cast<int>(size), XML_FALSE) == XML_STATUS_OK
               ? size
               : 0;
  }
};
