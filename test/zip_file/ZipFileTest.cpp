#include <HalStorage.h>
#include <ZipFile.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "test/Mutations.h"

namespace {

constexpr uint16_t METHOD_STORED = 0;
constexpr uint16_t METHOD_DEFLATED = 8;

// "Hello from the deflated entry. " repeated four times, raw deflate (no zlib header).
const std::string DEFLATED_TEXT = [] {
  std::string text;
  for (int i = 0; i < 4; i++) text += "Hello from the deflated entry. ";
  return text;
}();
const std::vector<uint8_t> DEFLATED_BYTES = {0xf3, 0x48, 0xcd, 0xc9, 0xc9, 0x57, 0x48, 0x2b, 0xca, 0xcf, 0x55, 0x28,
                                             0xc9, 0x48, 0x55, 0x48, 0x49, 0x4d, 0xcb, 0x49, 0x2c, 0x49, 0x4d, 0x51,
                                             0x48, 0xcd, 0x2b, 0x29, 0xaa, 0xd4, 0x53, 0xf0, 0xa0, 0xa5, 0x34, 0x00};

void putLe16(std::vector<uint8_t>& out, uint16_t value) {
  out.push_back(static_cast<uint8_t>(value));
  out.push_back(static_cast<uint8_t>(value >> 8));
}

void putLe32(std::vector<uint8_t>& out, uint32_t value) {
  putLe16(out, static_cast<uint16_t>(value));
  putLe16(out, static_cast<uint16_t>(value >> 16));
}

void putBytes(std::vector<uint8_t>& out, const std::string& bytes) {
  out.insert(out.end(), bytes.begin(), bytes.end());
}

// Minimal zip writer: local headers, central directory, end of central directory.
class ZipBuilder {
 public:
  ZipBuilder& addStored(const std::string& name, const std::string& content, const std::string& extra = "",
                        const std::string& comment = "") {
    entries.push_back({name, std::vector<uint8_t>(content.begin(), content.end()),
                       static_cast<uint32_t>(content.size()), METHOD_STORED, extra, comment, 0});
    return *this;
  }

  ZipBuilder& addDeflated(const std::string& name, const std::vector<uint8_t>& raw, uint32_t uncompressedSize) {
    entries.push_back({name, raw, uncompressedSize, METHOD_DEFLATED, "", "", 0});
    return *this;
  }

  std::vector<uint8_t> build() {
    std::vector<uint8_t> out;
    for (auto& entry : entries) {
      entry.localOffset = static_cast<uint32_t>(out.size());
      putLe32(out, 0x04034b50);
      putLe16(out, 20);  // version needed
      putLe16(out, 0);   // flags
      putLe16(out, entry.method);
      putLe32(out, 0);  // time + date
      putLe32(out, 0);  // crc, not checked by the reader
      putLe32(out, static_cast<uint32_t>(entry.data.size()));
      putLe32(out, entry.uncompressedSize);
      putLe16(out, static_cast<uint16_t>(entry.name.size()));
      putLe16(out, static_cast<uint16_t>(entry.extra.size()));
      putBytes(out, entry.name);
      putBytes(out, entry.extra);
      out.insert(out.end(), entry.data.begin(), entry.data.end());
    }
    centralDirOffset = static_cast<uint32_t>(out.size());
    for (const auto& entry : entries) {
      putLe32(out, 0x02014b50);
      putLe16(out, 20);  // version made by
      putLe16(out, 20);  // version needed
      putLe16(out, 0);   // flags
      putLe16(out, entry.method);
      putLe32(out, 0);  // time + date
      putLe32(out, 0);  // crc
      putLe32(out, static_cast<uint32_t>(entry.data.size()));
      putLe32(out, entry.uncompressedSize);
      putLe16(out, static_cast<uint16_t>(entry.name.size()));
      putLe16(out, static_cast<uint16_t>(entry.extra.size()));
      putLe16(out, static_cast<uint16_t>(entry.comment.size()));
      putLe16(out, 0);  // disk number start
      putLe16(out, 0);  // internal attributes
      putLe32(out, 0);  // external attributes
      putLe32(out, entry.localOffset);
      putBytes(out, entry.name);
      putBytes(out, entry.extra);
      putBytes(out, entry.comment);
    }
    const uint32_t centralDirSize = static_cast<uint32_t>(out.size()) - centralDirOffset;
    putLe32(out, 0x06054b50);
    putLe16(out, 0);  // this disk
    putLe16(out, 0);  // central directory disk
    putLe16(out, static_cast<uint16_t>(entries.size()));
    putLe16(out, static_cast<uint16_t>(entries.size()));
    putLe32(out, centralDirSize);
    putLe32(out, centralDirOffset);
    putLe16(out, 0);  // comment length
    return out;
  }

  uint32_t centralDirOffset = 0;

 private:
  struct Entry {
    std::string name;
    std::vector<uint8_t> data;
    uint32_t uncompressedSize;
    uint16_t method;
    std::string extra;
    std::string comment;
    uint32_t localOffset;
  };
  std::vector<Entry> entries;
};

class VectorSink : public Print {
 public:
  size_t write(uint8_t byte) override {
    bytes.push_back(byte);
    return 1;
  }
  size_t write(const uint8_t* data, size_t size) override {
    bytes.insert(bytes.end(), data, data + size);
    return size;
  }
  std::string text() const { return std::string(bytes.begin(), bytes.end()); }

 private:
  std::vector<uint8_t> bytes;
};

class ZipFileTest : public ::testing::Test {
 protected:
  // ZipFile keeps a reference to its path, so the fixture owns the string.
  const std::string path = "/books/sample.epub";

  void install(ZipBuilder& builder) {
    std::vector<uint8_t> bytes = builder.build();
    centralDirOffset = builder.centralDirOffset;
    Storage.setFile(path, std::move(bytes));
  }

  static size_t sizeOf(ZipFile& zip, const char* name) {
    size_t size = 0;
    EXPECT_TRUE(zip.getInflatedFileSize(name, &size)) << name;
    return size;
  }

  static std::string extract(ZipFile& zip, const char* name) {
    size_t size = 0;
    uint8_t* data = zip.readFileToMemory(name, &size, true);
    if (!data) {
      ADD_FAILURE() << "cannot extract " << name;
      return "";
    }
    std::string text(reinterpret_cast<const char*>(data), size);
    EXPECT_EQ(data[size], '\0');
    free(data);
    return text;
  }

  bool touchedCentralDirectory() const {
    return std::any_of(HalFile::readOffsets.begin(), HalFile::readOffsets.end(),
                       [this](size_t offset) { return offset >= centralDirOffset; });
  }

  uint32_t centralDirOffset = 0;
};

TEST_F(ZipFileTest, MutatedArchive) {
  ZipBuilder builder;
  builder.addStored("mimetype", "application/epub+zip")
      .addDeflated("chapter.xhtml", DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()));
  checkMutations(builder.build(), [&](const auto& bytes) {
    Storage.setFile(path, bytes);
    ZipFile zip(path);
    size_t size = 0;
    if (!zip.getInflatedFileSize("chapter.xhtml", &size) || size > 4096) return;
    VectorSink sink;
    if (zip.readFileToStream("chapter.xhtml", sink, 16)) EXPECT_EQ(sink.text().size(), size);
  });
}

TEST_F(ZipFileTest, ReportsSizesForStoredAndDeflatedEntries) {
  ZipBuilder builder;
  builder.addStored("mimetype", "application/epub+zip")
      .addDeflated("OEBPS/chapter.xhtml", DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()));
  install(builder);

  ZipFile zip(path);
  EXPECT_EQ(sizeOf(zip, "mimetype"), 20u);
  EXPECT_EQ(sizeOf(zip, "OEBPS/chapter.xhtml"), DEFLATED_TEXT.size());
}

TEST_F(ZipFileTest, ExtractsStoredAndDeflatedEntriesToMemory) {
  ZipBuilder builder;
  builder.addStored("mimetype", "application/epub+zip")
      .addDeflated("OEBPS/chapter.xhtml", DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()));
  install(builder);

  ZipFile zip(path);
  EXPECT_EQ(extract(zip, "OEBPS/chapter.xhtml"), DEFLATED_TEXT);
  EXPECT_EQ(extract(zip, "mimetype"), "application/epub+zip");
}

TEST_F(ZipFileTest, StreamsEntriesInChunks) {
  ZipBuilder builder;
  builder.addStored("mimetype", "application/epub+zip")
      .addDeflated("OEBPS/chapter.xhtml", DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()));
  install(builder);

  ZipFile zip(path);
  VectorSink deflated;
  ASSERT_TRUE(zip.readFileToStream("OEBPS/chapter.xhtml", deflated, 16));
  EXPECT_EQ(deflated.text(), DEFLATED_TEXT);
  VectorSink stored;
  ASSERT_TRUE(zip.readFileToStream("mimetype", stored, 7));
  EXPECT_EQ(stored.text(), "application/epub+zip");
}

TEST_F(ZipFileTest, LookupCacheDoesNotOutliveTheOpenArchive) {
  ZipBuilder before;
  before.addStored("a.txt", "aaaa").addStored("b.txt", "bb");
  install(before);

  ZipFile zip(path);
  EXPECT_EQ(sizeOf(zip, "b.txt"), 2u);

  // Replacing the archive can move the directory as well as change an entry.
  ZipBuilder after;
  after.addStored("a.txt", "a longer first member").addStored("b.txt", "bbbb");
  install(after);
  EXPECT_EQ(sizeOf(zip, "b.txt"), 4u);
}

TEST_F(ZipFileTest, ExtractAfterSizeQuerySkipsTheCentralDirectory) {
  ZipBuilder builder;
  builder.addStored("a.txt", "aaaa").addStored("b.txt", "bb").addStored("c.txt", "c");
  install(builder);

  ZipFile zip(path);
  // the lookup is only remembered while the archive stays open
  ASSERT_TRUE(zip.open());
  EXPECT_EQ(sizeOf(zip, "b.txt"), 2u);
  HalFile::readOffsets.clear();
  EXPECT_EQ(extract(zip, "b.txt"), "bb");
  EXPECT_FALSE(touchedCentralDirectory());

  // A different entry is a cache miss and must scan again.
  HalFile::readOffsets.clear();
  EXPECT_EQ(extract(zip, "c.txt"), "c");
  EXPECT_TRUE(touchedCentralDirectory());
}

TEST_F(ZipFileTest, AlternatingLookupsWrapAroundTheDirectoryCursor) {
  ZipBuilder builder;
  builder.addStored("one", "1").addStored("two", "22").addStored("three", "333").addStored("four", "4444");
  install(builder);

  ZipFile zip(path);
  // The cursor only survives while the archive stays open, as it does while
  // an EPUB loads. Each lookup then starts from the previous match, so going
  // backwards forces the scan to run off the end and wrap.
  ASSERT_TRUE(zip.open());
  EXPECT_EQ(sizeOf(zip, "four"), 4u);
  HalFile::readOffsets.clear();
  EXPECT_EQ(sizeOf(zip, "one"), 1u);
  // The known end of the directory lets the cursor wrap without rereading the footer.
  ASSERT_FALSE(HalFile::readOffsets.empty());
  EXPECT_EQ(HalFile::readOffsets.front(), centralDirOffset);
  EXPECT_EQ(sizeOf(zip, "three"), 3u);
  EXPECT_EQ(sizeOf(zip, "two"), 2u);
  EXPECT_EQ(sizeOf(zip, "four"), 4u);
  EXPECT_EQ(sizeOf(zip, "three"), 3u);
  EXPECT_EQ(sizeOf(zip, "one"), 1u);
}

TEST_F(ZipFileTest, MissingNamesFailWithoutBreakingLaterLookups) {
  ZipBuilder builder;
  builder.addStored("one.txt", "1").addStored("two.txt", "22").addStored("three.txt", "333");
  install(builder);

  ZipFile zip(path);
  ASSERT_TRUE(zip.open());
  size_t size = 0;
  EXPECT_FALSE(zip.getInflatedFileSize("missing.txt", &size));
  // Same length, different bytes; and a prefix of a real name.
  EXPECT_FALSE(zip.getInflatedFileSize("ona.txt", &size));
  EXPECT_FALSE(zip.getInflatedFileSize("one.tx", &size));
  EXPECT_EQ(sizeOf(zip, "two.txt"), 2u);
  // From a cursor in the middle of the directory the miss must wrap once and stop.
  EXPECT_FALSE(zip.getInflatedFileSize("missing.txt", &size));
  EXPECT_EQ(sizeOf(zip, "one.txt"), 1u);
  EXPECT_EQ(nullptr, zip.readFileToMemory("missing.txt"));
}

TEST_F(ZipFileTest, SkipsOversizedNamesAndEntriesWithExtraFieldsAndComments) {
  const std::string longName(300, 'n');
  ZipBuilder builder;
  builder.addStored(longName, "long")
      .addStored("with-extra", "extra", std::string(12, 'x'), "a comment")
      .addStored("plain", "plain!");
  install(builder);

  ZipFile zip(path);
  ASSERT_TRUE(zip.open());
  size_t size = 0;
  EXPECT_FALSE(zip.getInflatedFileSize(longName.c_str(), &size));
  EXPECT_EQ(sizeOf(zip, "plain"), 6u);
  EXPECT_EQ(sizeOf(zip, "with-extra"), 5u);
  EXPECT_EQ(extract(zip, "with-extra"), "extra");
  EXPECT_EQ(extract(zip, "plain"), "plain!");
}

TEST_F(ZipFileTest, PreloadedDirectoryServesLookupsWithoutOpeningTheArchive) {
  ZipBuilder builder;
  builder.addStored("a.txt", "aaaa").addStored("b.txt", "bb");
  install(builder);

  ZipFile zip(path);
  ASSERT_TRUE(zip.loadAllFileStatSlims());
  const int opensAfterPreload = Storage.openCount;
  ASSERT_TRUE(zip.loadAllFileStatSlims());
  EXPECT_EQ(sizeOf(zip, "a.txt"), 4u);
  EXPECT_EQ(sizeOf(zip, "b.txt"), 2u);
  EXPECT_EQ(Storage.openCount, opensAfterPreload);
}

TEST_F(ZipFileTest, FindsTheFooterAcrossWindowsAndIgnoresSignaturesInComments) {
  ZipBuilder builder;
  builder.addStored("chap.xhtml", "Chapter");
  for (const size_t length : {1015, 65535}) {
    auto bytes = builder.build();
    bytes.resize(bytes.size() - 2);
    putLe16(bytes, length);
    std::string comment(length, 'x');
    comment.replace(length - 40, 4, "PK\x05\x06");
    putBytes(bytes, comment);
    Storage.setFile(path, std::move(bytes));
    ZipFile zip(path);
    EXPECT_EQ(extract(zip, "chap.xhtml"), "Chapter");
  }
}

TEST_F(ZipFileTest, BatchesChapterSizesAcrossDirectoryBlocks) {
  ZipBuilder builder;
  std::deque<ZipFile::SizeTarget> targets;
  std::deque<uint32_t> sizes(200);
  for (uint16_t i = 0; i < sizes.size(); ++i) {
    const std::string name = "chapter-" + std::to_string(i) + ".xhtml";
    builder.addStored(name, std::string(i + 1, 'a'), "extra", "comment");
    targets.push_back({ZipFile::fnvHash64(name.data(), name.size()), static_cast<uint16_t>(name.size()), i});
  }
  std::sort(targets.begin(), targets.end(), [](const auto& a, const auto& b) { return a.hash < b.hash; });
  install(builder);
  ZipFile zip(path);
  EXPECT_EQ(zip.fillUncompressedSizes(targets, sizes), 200);
  for (size_t i = 0; i < sizes.size(); ++i) EXPECT_EQ(sizes[i], i + 1);
  EXPECT_LT(HalFile::readOffsets.size(), 30u);
}

TEST_F(ZipFileTest, RefusesEntriesThatCrossTheDirectoryBoundary) {
  ZipBuilder builder;
  builder.addStored("a", "one").addStored("b", "two");
  auto bytes = builder.build();
  bytes[builder.centralDirOffset + 47 + 28] = 100;  // second filename would run past the directory
  Storage.setFile(path, std::move(bytes));
  ZipFile zip(path);
  EXPECT_FALSE(zip.loadAllFileStatSlims());
  std::vector<std::string> names;
  EXPECT_FALSE(zip.enumerateFilePaths([&](std::string_view name) { names.emplace_back(name); }));
  EXPECT_EQ(names, std::vector<std::string>{"a"});

  bytes = builder.build();
  bytes[26] = 200;  // local header points beyond the archive
  Storage.setFile(path, std::move(bytes));
  EXPECT_EQ(zip.readFileToMemory("a"), nullptr);
}

TEST_F(ZipFileTest, RejectsArchivesWithoutAnEndOfCentralDirectoryRecord) {
  Storage.setFile(path, std::vector<uint8_t>(64, 0));
  ZipFile zip(path);
  size_t size = 0;
  EXPECT_FALSE(zip.getInflatedFileSize("anything", &size));

  Storage.setFile(path, std::vector<uint8_t>(8, 'P'));
  ZipFile tiny(path);
  EXPECT_FALSE(tiny.getInflatedFileSize("anything", &size));
}

}  // namespace

TEST_F(ZipFileTest, SharesDirectoryAcrossIndependentReaders) {
  ZipBuilder builder;
  for (int i = 0; i < 1000; ++i) builder.addStored("chapter-" + std::to_string(i) + ".xhtml", "test");
  builder.addDeflated("compressed", DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()));
  install(builder);
  ZipFile archive(path);
  ASSERT_TRUE(archive.loadAllFileStatSlims());
  for (int i = 0; i < 500; ++i) {
    auto reader = archive.reader();
    ASSERT_EQ(sizeOf(reader, ("chapter-" + std::to_string(2 * i) + ".xhtml").c_str()), 4u);
  }
  EXPECT_LT(HalFile::readOffsets.size(), 40u);
  EXPECT_EQ(Storage.openCount, 1);
  auto reader = archive.reader();
  size_t size = 0;
  EXPECT_FALSE(reader.getInflatedFileSize("missing", &size));
  EXPECT_EQ(extract(reader, "compressed"), DEFLATED_TEXT);
}

TEST_F(ZipFileTest, DuplicateOrOversizeDirectoryFallsBackToScan) {
  ZipBuilder builder;
  builder.addStored("file", "first").addStored("file", "second");
  install(builder);
  ZipFile archive(path);
  EXPECT_FALSE(archive.loadAllFileStatSlims());
  auto reader = archive.reader();
  EXPECT_EQ(extract(reader, "file"), "first");
  ZipBuilder large;
  for (int i = 0; i < 10; i++) large.addStored(std::to_string(i), "data", "", std::string(60000, 'x'));
  install(large);
  EXPECT_FALSE(archive.loadAllFileStatSlims());
  EXPECT_EQ(extract(archive, "9"), "data");
}
