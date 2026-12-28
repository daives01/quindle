#pragma once
#include <BufferedFile.h>
#include <HalMemory.h>
#include <Print.h>

#include <algorithm>
#include <deque>
#include <optional>
#include <vector>

#include "expat.h"

class BookMetadataCache;

class ContentOpfParser final : public Print {
  enum ParserState {
    START,
    IN_PACKAGE,
    IN_METADATA,
    IN_BOOK_TITLE,
    IN_BOOK_AUTHOR,
    IN_BOOK_LANGUAGE,
    IN_BOOK_IDENTIFIER,
    IN_META_TEXT,
    IN_MANIFEST,
    IN_SPINE,
    IN_GUIDE,
  };

  const std::string& cachePath;
  const std::string& baseContentPath;
  size_t remainingSize;
  XML_Parser parser = nullptr;
  ParserState state = START;
  BookMetadataCache* cache;
  const bool metadataOnly;
  bool metadataComplete = false;
  size_t cssPathBytes = 0;
  static constexpr size_t MANIFEST_CAPACITY = 64 * 1024;
  HalMemory::PsramBuffer manifest;
  size_t manifestBytes = 0;
  bool usedItemFile = false;
  HalFile tempItemStore;
  std::optional<serialization::BufferedFileWriter> manifestWriter;
  std::optional<serialization::BufferedFileReader> manifestReader;
  std::string coverItemId;
  bool hasExplicitStartReference = false;
  // XML character data is allowed to arrive in several callbacks for one text
  // node (notably around character references). Keep whitespace and creator
  // separation as element state rather than inferring either from callbacks.
  bool metadataSpacePending = false;
  bool authorSeparatorPending = false;

  std::string identifierText;
  std::string identifierScheme;
  std::string metaText;
  std::string metaProperty;
  std::string metaRefines;
  std::string metaId;
  struct CollectionMetadata {
    std::string id;
    std::string title;
    std::optional<float> index;
    bool isSeries = false;
  };
  std::vector<CollectionMetadata> collectionCandidates;
  std::string calibreSeries;
  std::optional<float> calibreSeriesIndex;

  // Index for fast idref→href lookup (binary search by hash and length)
  struct ItemIndexEntry {
    uint32_t idHash;  // FNV-1a hash of itemId
    uint16_t idLen;   // length for collision reduction
    uint16_t hrefLen;
    uint32_t offset;  // PSRAM prefix followed by .items.bin
  };
  std::deque<ItemIndexEntry> itemIndex;

  // FNV-1a hash function
  static uint32_t fnvHash(const std::string& s) {
    uint32_t hash = 2166136261u;
    for (char c : s) {
      hash ^= static_cast<uint8_t>(c);
      hash *= 16777619u;
    }
    return hash;
  }

  static void startElement(void* userData, const XML_Char* name, const XML_Char** atts);
  static void characterData(void* userData, const XML_Char* s, int len);
  static void endElement(void* userData, const XML_Char* name);

 public:
  static constexpr size_t MAX_CSS_FILES = 2048;
  static constexpr size_t MAX_CSS_PATH_BYTES = 256 * 1024;
  std::string title;
  std::string author;
  std::string language;
  std::string isbn;
  std::string asin;
  std::string series;
  std::optional<float> seriesIndex;
  std::string tocNcxPath;
  std::string tocNavPath;  // EPUB 3 nav document path
  std::string coverItemHref;
  std::string guideCoverPageHref;  // Guide reference with type="cover" or "cover-page" (points to XHTML wrapper)
  std::string textReferenceHref;
  std::vector<std::string> cssFiles;  // CSS stylesheet paths

  explicit ContentOpfParser(const std::string& cachePath, const std::string& baseContentPath, const size_t xmlSize,
                            BookMetadataCache* cache, const bool metadataOnly = false)
      : cachePath(cachePath),
        baseContentPath(baseContentPath),
        remainingSize(xmlSize),
        cache(cache),
        metadataOnly(metadataOnly) {}
  ~ContentOpfParser() override;

  bool setup();

  size_t write(uint8_t) override;
  size_t write(const uint8_t* buffer, size_t size) override;
};
