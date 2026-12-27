#include "ArticleEpub.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string_view>

#include "ArticleHtml.h"

namespace news {
namespace {

uint32_t crc32(const std::string_view data, uint32_t crc) {
  constexpr uint32_t TABLE[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
                                  0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
                                  0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
  for (const char c : data) {
    crc ^= static_cast<uint8_t>(c);
    crc = TABLE[crc & 15] ^ (crc >> 4);
    crc = TABLE[crc & 15] ^ (crc >> 4);
  }
  return crc;
}

// Files stored without compression: articles are small, and this needs no working memory.
class StoredZip {
 public:
  explicit StoredZip(const ByteSink& sink) : sink(sink) {}

  void add(const char* name, const std::string_view data) { add(name, {data}); }

  void add(const char* name, const std::initializer_list<std::string_view> parts) {
    if (!ok) return;
    const uint32_t offset = written;
    uint32_t crc = ~0u;
    uint32_t size = 0;
    for (const auto part : parts) {
      crc = crc32(part, crc);
      size += part.size();
    }
    std::string fields;
    put(fields, 20, 2);      // version needed
    put(fields, 0x0800, 2);  // UTF-8 names
    put(fields, 0, 2);       // stored
    put(fields, 0, 2);       // time
    put(fields, 0x21, 2);    // 1980-01-01
    put(fields, ~crc, 4);
    put(fields, size, 4);
    put(fields, size, 4);
    put(fields, strlen(name), 2);
    put(fields, 0, 2);
    write("PK\x03\x04" + fields + name);
    for (const auto part : parts) {
      if (!part.empty()) write(part);
    }

    directory += "PK\x01\x02";
    put(directory, 20, 2);
    directory += fields;
    put(directory, 0, 2);  // comment
    put(directory, 0, 2);  // disk
    put(directory, 0, 2);
    put(directory, 0, 4);
    put(directory, offset, 4);
    directory += name;
    ++count;
  }

  bool finish() {
    const uint32_t offset = written;
    write(directory);
    std::string end = "PK\x05\x06";
    put(end, 0, 4);
    put(end, count, 2);
    put(end, count, 2);
    put(end, directory.size(), 4);
    put(end, offset, 4);
    put(end, 0, 2);
    write(end);
    return ok;
  }

 private:
  static void put(std::string& out, uint32_t value, int bytes) {
    for (; bytes > 0; --bytes, value >>= 8) out += static_cast<char>(value & 0xFF);
  }

  void write(const std::string_view data) {
    ok = ok && sink(data.data(), data.size());
    written += static_cast<uint32_t>(data.size());
  }

  const ByteSink& sink;
  std::string directory;
  uint32_t written = 0;
  uint32_t count = 0;
  bool ok = true;
};

std::string escaped(const std::string& text) {
  std::string out;
  appendXmlText(out, text.data(), text.size());
  return out;
}

}  // namespace

bool writeArticleEpub(const Article& article, const uint32_t id, const ByteSink& sink) {
  const std::string title = escaped(article.title);
  char identifier[24];
  snprintf(identifier, sizeof(identifier), "news-%08lx", static_cast<unsigned long>(id));

  StoredZip zip(sink);
  zip.add("mimetype", "application/epub+zip");
  zip.add("META-INF/container.xml",
          "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
          "<rootfiles><rootfile full-path=\"content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles>"
          "</container>");
  zip.add("content.opf",
          "<?xml version=\"1.0\" encoding=\"utf-8\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\" "
          "unique-identifier=\"id\"><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"id\">" +
              std::string(identifier) + "</dc:identifier><dc:title>" + title + "</dc:title><dc:creator>" +
              escaped(article.source) +
              "</dc:creator><dc:language>en</dc:language></metadata><manifest>"
              "<item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/>"
              "<item id=\"a\" href=\"article.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
              "<spine toc=\"ncx\"><itemref idref=\"a\"/></spine></package>");
  zip.add("toc.ncx",
          "<?xml version=\"1.0\" encoding=\"utf-8\"?><ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" "
          "version=\"2005-1\"><head/><docTitle><text>" +
              title + "</text></docTitle><navMap><navPoint id=\"a\" playOrder=\"1\"><navLabel><text>" + title +
              "</text></navLabel><content src=\"article.xhtml\"/></navPoint></navMap></ncx>");
  std::string page =
      "<?xml version=\"1.0\" encoding=\"utf-8\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>" + title +
      "</title></head><body><h1>" + title + "</h1>";
  if (!article.byline.empty()) page += "<p><em>" + escaped(article.byline) + "</em></p>";
  zip.add("article.xhtml", {page, article.body, "</body></html>"});
  return zip.finish();
}

}  // namespace news
