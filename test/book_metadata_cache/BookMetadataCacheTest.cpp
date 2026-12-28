#include <HalStorage.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "Epub/BookMetadataCache.h"
#include "Epub/Href.h"
#include "Epub/parsers/CoverImageParser.h"
#include "Epub/parsers/TocNavParser.h"
#include "Epub/parsers/TocNcxParser.h"
#include "ZipFile.h"
#include "test/Mutations.h"
#include "test/ScopedTempDir.h"

// Counting allocator: heap bytes allocated while `counting` is set and not yet freed.
namespace heap {
bool counting = false;
size_t live = 0;

struct alignas(std::max_align_t) Header {
  size_t size;
  bool counted;
};

void* allocate(const size_t size) {
  auto* header = static_cast<Header*>(std::malloc(sizeof(Header) + size));
  if (!header) return nullptr;
  header->size = size;
  header->counted = counting;
  if (counting) live += size;
  return header + 1;
}

void release(void* p) {
  if (!p) return;
  auto* header = static_cast<Header*>(p) - 1;
  if (header->counted) live -= header->size;
  std::free(header);
}
}  // namespace heap

void* operator new(const size_t size) {
  void* p = heap::allocate(size);
  if (!p) throw std::bad_alloc();
  return p;
}
void* operator new[](const size_t size) { return operator new(size); }
void* operator new(const size_t size, const std::nothrow_t&) noexcept { return heap::allocate(size); }
void* operator new[](const size_t size, const std::nothrow_t&) noexcept { return heap::allocate(size); }
void operator delete(void* p) noexcept { heap::release(p); }
void operator delete[](void* p) noexcept { heap::release(p); }
void operator delete(void* p, size_t) noexcept { heap::release(p); }
void operator delete[](void* p, size_t) noexcept { heap::release(p); }

namespace {

std::string chapterHref(const int i) { return "OEBPS/Text/chapter" + std::to_string(i) + ".xhtml"; }
// Empty chapters, some across the window edge at item 32, give equal running totals.
uint32_t chapterBytes(const int i) {
  return (i % 37 == 5 || (i >= 30 && i < 35)) ? 0 : 1500 + static_cast<uint32_t>(i) * 7919 % 30000;
}

// Writes book.bin through the cache's own writer; returns every chapter's cumulative size.
std::vector<uint32_t> buildBook(const std::string& dir, const int spineCount) {
  zipEntrySizes.clear();
  std::vector<uint32_t> cumulative;
  for (int i = 0; i < spineCount; i++) {
    zipEntrySizes[chapterHref(i)] = chapterBytes(i);
    cumulative.push_back((i > 0 ? cumulative.back() : 0) + chapterBytes(i));
  }
  BookMetadataCache cache(dir);
  EXPECT_TRUE(cache.beginWrite() && cache.beginContentOpfPass());
  for (int i = 0; i < spineCount; i++) cache.createSpineEntry(chapterHref(i));
  EXPECT_TRUE(cache.endContentOpfPass() && cache.beginTocPass());
  for (int i = 0; i < spineCount; i++) cache.createTocEntry("Chapter " + std::to_string(i), chapterHref(i), "", 1);
  EXPECT_TRUE(cache.endTocPass() && cache.endWrite());
  EXPECT_TRUE(cache.buildBookBin("book.epub", {}));
  EXPECT_TRUE(cache.cleanupTmpFiles());
  return cumulative;
}

}  // namespace

TEST(BookMetadataCacheToc, DuplicateHrefKeepsFirstSpinePosition) {
  const ScopedTempDir tempDir;
  BookMetadataCache cache(tempDir.path().string());
  ASSERT_TRUE(cache.beginWrite() && cache.beginContentOpfPass());
  for (int i = 0; i < 40; ++i) cache.createSpineEntry(chapterHref(i % 20));
  ASSERT_TRUE(cache.endContentOpfPass() && cache.beginTocPass());
  cache.createTocEntry("Repeated", chapterHref(7), "", 1);
  ASSERT_TRUE(cache.endTocPass() && cache.endWrite());
  ASSERT_TRUE(cache.buildBookBin("book.epub", {}) && cache.load());
  EXPECT_EQ(cache.getTocEntry(0).spineIndex, 7);
}

TEST(BookMetadataCacheToc, LinksOnlyEntriesInTheSameSpine) {
  const ScopedTempDir tempDir;
  BookMetadataCache cache(tempDir.path().string());
  ASSERT_TRUE(cache.beginWrite() && cache.beginContentOpfPass());
  for (int i = 0; i < 3; ++i) cache.createSpineEntry(chapterHref(i));
  ASSERT_TRUE(cache.endContentOpfPass() && cache.beginTocPass());
  for (int spine : {0, 2, 0, 9, 0}) cache.createTocEntry("Story", chapterHref(spine), "start", 1);
  ASSERT_TRUE(cache.endTocPass() && cache.endWrite());
  ASSERT_TRUE(cache.buildBookBin("book.epub", {}) && cache.load());
  EXPECT_EQ(cache.getTocAnchors(0).size(), 3u);
  EXPECT_TRUE(cache.getTocAnchors(1).empty());
  EXPECT_EQ(cache.getSpineEntry(0).tocIndex, 0);
  EXPECT_EQ(cache.getSpineEntry(1).tocIndex, 0);  // inherited
  EXPECT_EQ(cache.getSpineEntry(2).tocIndex, 1);
  EXPECT_EQ(cache.getTocEntry(0).nextInSpine, 2);
  EXPECT_EQ(cache.getTocEntry(2).nextInSpine, 4);
  EXPECT_EQ(cache.getTocEntry(4).nextInSpine, -1);
  EXPECT_EQ(cache.getTocEntry(1).nextInSpine, -1);
  EXPECT_EQ(cache.getTocEntry(3).nextInSpine, -1);
}

TEST(BookMetadataCacheToc, PreviousFormatKeepsProgressDuringUpgrade) {
  const ScopedTempDir tempDir;
  const auto dir = tempDir.path().string();
  const auto sizes = buildBook(dir, 1);
  const auto path = tempDir.path() / "book.bin";
  for (int version : {13, 12, 11}) {
    std::fstream(path, std::ios::in | std::ios::out | std::ios::binary).put(version);
    if (version == 11) std::filesystem::resize_file(path, std::filesystem::file_size(path) - sizeof(int16_t));

    bool upgrade = false;
    BookMetadataCache cache(dir);
    EXPECT_FALSE(cache.load(&upgrade));
    EXPECT_TRUE(upgrade);
    uint32_t before, through, total, first;
    ASSERT_TRUE(BookMetadataCache::readProgressSizes(dir, 0, before, through, total, first));
    EXPECT_EQ(through, sizes.front());
    EXPECT_EQ(total, sizes.front());
  }
}

TEST(BookMetadataCacheToc, RejectsTruncatedTocInsteadOfPublishingPartialCache) {
  const ScopedTempDir tempDir;
  const auto existing = buildBook(tempDir.path().string(), 3);
  BookMetadataCache cache(tempDir.path().string());
  ASSERT_TRUE(cache.beginWrite() && cache.beginContentOpfPass());
  cache.createSpineEntry(chapterHref(0));
  ASSERT_TRUE(cache.endContentOpfPass() && cache.beginTocPass());
  cache.createTocEntry("Chapter", chapterHref(0), "", 1);
  ASSERT_TRUE(cache.endTocPass() && cache.endWrite());
  std::filesystem::resize_file(tempDir.path() / "toc.bin.tmp", 2);
  EXPECT_FALSE(cache.buildBookBin("book.epub", {}));
  EXPECT_FALSE(std::filesystem::exists(tempDir.path() / "book.bin.tmp"));
  ASSERT_TRUE(cache.load());
  EXPECT_EQ(cache.getCumulativeSize(2), existing.back());
}

// A loaded book must not hold heap per chapter: 5,000 chapters may hold at most 1 KB more than 30.
TEST(BookMetadataCacheHeap, ResidentHeapDoesNotGrowWithSpineCount) {
  size_t resident[2] = {};
  for (const int spineCount : {30, 5000}) {
    const ScopedTempDir tempDir;
    const auto cacheDir = tempDir.path().string();
    const std::vector<uint32_t> cumulative = buildBook(cacheDir, spineCount);
    BookMetadataCache cache(cacheDir);
    heap::live = 0;
    heap::counting = true;
    EXPECT_TRUE(cache.load());
    const size_t loaded = heap::live;
    for (int i = 0; i < spineCount; i++) EXPECT_EQ(cache.getCumulativeSize(i), cumulative[i]) << "spine " << i;
    EXPECT_EQ(heap::live, loaded) << spineCount << " chapters";
    heap::counting = false;
    resident[spineCount == 5000] = loaded;
  }
  EXPECT_LE(resident[1], resident[0] + 1024) << "30 chapters: " << resident[0] << " B";
}

// book.bin cut short inside a window: the window answers the total before it, never less.
TEST(BookMetadataCacheSizes, TruncatedWindowFallsBackToTheTotalBeforeIt) {
  const ScopedTempDir tempDir;
  const auto cacheDir = tempDir.path().string();
  const std::vector<uint32_t> cumulative = buildBook(cacheDir, 100);
  const auto path = tempDir.path() / "book.bin";
  std::ifstream in(path, std::ios::binary);
  const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const size_t href = bytes.find(chapterHref(64));
  ASSERT_NE(href, std::string::npos);
  BookMetadataCache cache(cacheDir);
  ASSERT_TRUE(cache.load());
  EXPECT_EQ(cache.getCumulativeSize(0), cumulative[0]);
  std::filesystem::resize_file(path, href + chapterHref(64).size());  // just before item 64's size
  EXPECT_EQ(cache.getCumulativeSize(63), cumulative[63]);
  EXPECT_EQ(cache.getCumulativeSize(64), cumulative[63]);
  // A lookup into that window tries the refill once and keeps the fallback; the next lookup retries.
  for (int attempt = 0; attempt < 2; attempt++) {
    const int opens = Storage.readOpens;
    EXPECT_EQ(cache.getSpineIndexForSize(cumulative[70]), 95);
    EXPECT_EQ(Storage.readOpens - opens, 1) << "attempt " << attempt;
  }
}

// The lookup answers what a scan of every item answers, for every boundary, and reads at most one window.
TEST(BookMetadataCacheSizes, SpineIndexForSizeMatchesLinearScan) {
  for (const int spineCount : {100, 5000}) {
    const ScopedTempDir tempDir;
    const auto cacheDir = tempDir.path().string();
    const std::vector<uint32_t> cumulative = buildBook(cacheDir, spineCount);
    BookMetadataCache scanned(cacheDir);
    BookMetadataCache cache(cacheDir);
    ASSERT_TRUE(scanned.load() && cache.load());
    std::vector<uint32_t> totals;
    for (int i = 0; i < spineCount; i++) totals.push_back(scanned.getCumulativeSize(i));
    const uint32_t bookSize = cumulative.back();
    std::vector<uint32_t> targets = {0, bookSize - 1, bookSize, bookSize + 1, 0};
    for (const uint32_t total : cumulative) targets.insert(targets.end(), {total - 1, total, total + 1});
    for (const uint32_t size : targets) {
      int expected = -1;
      for (int i = 0; i < spineCount && expected < 0; i++) {
        if (totals[i] >= size) expected = i;
      }
      const int opens = Storage.readOpens;
      EXPECT_EQ(cache.getSpineIndexForSize(size), expected) << spineCount << " items, size " << size;
      EXPECT_LE(Storage.readOpens - opens, 1) << spineCount << " items, size " << size;
    }
  }
}

TEST(BookMetadataCacheSizes, CachedProgressReadsOnlyRequiredSpines) {
  for (const int count : {30, 5000}) {
    const ScopedTempDir tempDir;
    const auto dir = tempDir.path().string();
    const auto cumulative = buildBook(dir, count);
    uint32_t before = 0, through = 0, total = 0, first = 0;
    for (const int spine : {0, 5, count - 1, count}) {
      ASSERT_TRUE(BookMetadataCache::readProgressSizes(dir, spine, before, through, total, first));
      EXPECT_EQ(first, cumulative.front());
      EXPECT_EQ(total, cumulative.back());
      EXPECT_EQ(before, spine ? cumulative[spine - 1] : 0);
      EXPECT_EQ(through, cumulative[std::min(spine, count - 1)]);
    }
    EXPECT_FALSE(BookMetadataCache::readProgressSizes(dir, count + 1, before, through, total, first));
    std::filesystem::resize_file(tempDir.path() / "book.bin", 8);
    EXPECT_FALSE(BookMetadataCache::readProgressSizes(dir, 0, before, through, total, first));
  }
}

// A nav title with soft hyphens (Calibre adds them to every HTML file) is stored without them.
TEST(BookMetadataCacheToc, TitleIsStoredWithoutSoftHyphens) {
  const ScopedTempDir tempDir;
  zipEntrySizes.clear();
  zipEntrySizes[chapterHref(0)] = 1000;
  BookMetadataCache cache(tempDir.path().string());
  ASSERT_TRUE(cache.beginWrite() && cache.beginContentOpfPass());
  cache.createSpineEntry(chapterHref(0));
  ASSERT_TRUE(cache.endContentOpfPass() && cache.beginTocPass());
  cache.createTocEntry(
      "\xC2\xAD"
      "Ca\xC2\xADp\xC3\xADtu\xC2\xADlo 1\xC2\xAD"
      // A soft hyphen between a letter and its combining mark must not stop them composing.
      " caf"
      "e\xC2\xAD\xCC\x81",
      chapterHref(0), "", 1);
  ASSERT_TRUE(cache.endTocPass() && cache.endWrite());
  ASSERT_TRUE(cache.buildBookBin("book.epub", {}));
  ASSERT_TRUE(cache.load());
  EXPECT_EQ(cache.getTocEntry(0).title, "Cap\xC3\xADtulo 1 caf\xC3\xA9");
}

TEST(BookMetadataCacheToc, DamagedCacheKeepsEveryEntryInBounds) {
  const ScopedTempDir tempDir;
  const auto dir = tempDir.path().string();
  buildBook(dir, 3);
  const auto path = tempDir.path() / "book.bin";
  std::ifstream input(path, std::ios::binary);
  const std::string book{std::istreambuf_iterator<char>(input), {}};
  checkMutations(book, [&](const std::string& damaged) {
    std::ofstream(path, std::ios::binary).write(damaged.data(), damaged.size());
    BookMetadataCache cache(dir);
    if (!cache.load()) return;
    ASSERT_LE(cache.getSpineCount(), static_cast<int>(book.size()));
    ASSERT_LE(cache.getTocCount(), static_cast<int>(book.size()));
    for (int i = 0; i < cache.getSpineCount(); ++i) EXPECT_LE(cache.getSpineEntry(i).href.size(), book.size());
    for (int i = 0; i < cache.getTocCount(); ++i) {
      const auto entry = cache.getTocEntry(i);
      EXPECT_LE(entry.title.size(), book.size());
      EXPECT_LT(entry.spineIndex, cache.getSpineCount());
      EXPECT_LT(entry.nextInSpine, cache.getTocCount());
    }
  });
}

TEST(BookMetadataCacheToc, ResolvesReferencesFromTheirSourceDocument) {
  const ScopedTempDir tempDir;
  BookMetadataCache cache(tempDir.path().string());
  ASSERT_TRUE(cache.beginWrite() && cache.beginContentOpfPass());
  for (auto path : {"notes.xhtml", "OPS/Notes/notes.xhtml", "OPS/Text/ch#1.xhtml"}) cache.createSpineEntry(path);
  ASSERT_TRUE(cache.endContentOpfPass() && cache.beginTocPass());
  const std::string ncx = "OPS/Nav/toc.ncx";
  const std::string xml =
      "<ncx><navMap><navPoint><navLabel><text>Chapter</text></navLabel>"
      "<content src='../Text/ch%231.xhtml#sec%201'/></navPoint></navMap></ncx>";
  TocNcxParser parser(ncx, xml.size(), &cache);
  ASSERT_TRUE(parser.setup());
  ASSERT_EQ(parser.write(reinterpret_cast<const uint8_t*>(xml.data()), xml.size()), xml.size());
  ASSERT_TRUE(cache.endTocPass() && cache.endWrite());
  ASSERT_TRUE(cache.buildBookBin("book.epub", {}) && cache.load());
  EXPECT_EQ(cache.getTocEntry(0).spineIndex, 2);
  EXPECT_EQ(cache.getTocEntry(0).anchor, "sec 1");
  std::string anchor;
  EXPECT_EQ(cache.findSpinePath(epub::resolveHref("OPS/Text/ch#1.xhtml", "../Notes/notes.xhtml#n%201", anchor)), 1);
  EXPECT_EQ(anchor, "n 1");
  EXPECT_EQ(cache.findSpinePath("missing/notes.xhtml"), -1);
  EXPECT_EQ(cache.findSpinePath("missing/ch#1.xhtml"), 2);
}

TEST(BookMetadataCacheToc, NavLinksResolveWithinTheDocumentAndItsDecodedDirectory) {
  const ScopedTempDir tempDir;
  BookMetadataCache cache(tempDir.path().string());
  const std::string nav = "Part#1/nav.xhtml";
  ASSERT_TRUE(cache.beginWrite() && cache.beginContentOpfPass());
  cache.createSpineEntry(nav);
  cache.createSpineEntry("Part#1/next chapter.xhtml");
  ASSERT_TRUE(cache.endContentOpfPass() && cache.beginTocPass());
  const std::string xml =
      "<html><body><nav epub:type='toc'><ol><li><a href='#intro'>Intro&mdash;One</a></li>"
      "<li><a href='next%20chapter.xhtml#part%202'>Next</a></li></ol></nav></body></html>";
  TocNavParser parser(nav, xml.size(), &cache);
  ASSERT_TRUE(parser.setup());
  ASSERT_EQ(parser.write(reinterpret_cast<const uint8_t*>(xml.data()), xml.size()), xml.size());
  ASSERT_TRUE(cache.endTocPass() && cache.endWrite());
  ASSERT_TRUE(cache.buildBookBin("book.epub", {}) && cache.load());
  ASSERT_EQ(cache.getTocCount(), 2);
  EXPECT_EQ(cache.getTocEntry(0).spineIndex, 0);
  EXPECT_EQ(cache.getTocEntry(0).anchor, "intro");
  EXPECT_EQ(cache.getTocEntry(0).title, "Intro—One");
  EXPECT_EQ(cache.getTocEntry(1).spineIndex, 1);
  EXPECT_EQ(cache.getTocEntry(1).anchor, "part 2");
}

TEST(BookMetadataCacheToc, BoundsAnchorCountAndBytes) {
  const ScopedTempDir tempDir;
  BookMetadataCache cache(tempDir.path().string());
  ASSERT_TRUE(cache.beginWrite() && cache.beginContentOpfPass());
  for (int i = 0; i < 2; ++i) cache.createSpineEntry(chapterHref(i));
  ASSERT_TRUE(cache.endContentOpfPass() && cache.beginTocPass());
  for (int i = 0; i < 1025; ++i) {
    cache.createTocEntry("Short", chapterHref(0), std::to_string(i), 1);
    if (i < 65) cache.createTocEntry("Long", chapterHref(1), std::string(1024, 'a'), 1);
  }
  ASSERT_TRUE(cache.endTocPass() && cache.endWrite());
  ASSERT_TRUE(cache.buildBookBin("book.epub", {}) && cache.load());
  EXPECT_EQ(cache.getTocAnchors(0).size(), 1024u);
  EXPECT_EQ(cache.getTocAnchors(1).size(), 64u);
}

TEST(BookMetadataCacheToc, ConcurrentSpineAndTocReadsKeepTheirPositions) {
  const ScopedTempDir tempDir;
  const auto dir = tempDir.path().string();
  buildBook(dir, 64);
  BookMetadataCache cache(dir);
  ASSERT_TRUE(cache.load());
  std::thread reader([&] {
    for (int i = 0; i < 512; ++i) EXPECT_EQ(cache.getSpineEntry(i % 64).href, chapterHref(i % 64));
  });
  for (int i = 0; i < 512; ++i) EXPECT_EQ(cache.getTocEntry(i % 64).title, "Chapter " + std::to_string(i % 64));
  reader.join();
}

TEST(CoverImageParser, ResolvesLocalRasterInWrapperDirectory) {
  const std::string source = "OPS/Covers/wrapper.svg";
  for (const std::string tag :
       {"<image xlink:href='../Art/front%20cover.jpg'/>", "<svg:image href='../Art/front%20cover.jpg'/>",
        "<img src='../Art/front%20cover.jpg'/>"}) {
    CoverImageParser parser(source);
    const std::string xml =
        "<svg><image href='https://example.org/image.png'/><image href='other.svg'/>" + tag + "</svg>";
    for (char c : xml)
      if (!parser.write(c)) break;
    EXPECT_EQ(parser.finish(), "OPS/Art/front cover.jpg");
  }
}
