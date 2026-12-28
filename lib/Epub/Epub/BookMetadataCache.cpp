#include "BookMetadataCache.h"

#include <BufferedFile.h>
#include <Logging.h>
#include <Serialization.h>
#include <Utf8.h>
#include <ZipFile.h>

#include <deque>
#include <mutex>
#include <optional>
#include <utility>

#include "FsHelpers.h"

namespace {
constexpr uint8_t BOOK_CACHE_VERSION = 14;
constexpr uint8_t FIRST_COMPATIBLE_SPINE_VERSION = 11;
constexpr char bookBinFile[] = "/book.bin";
constexpr char tmpSpineBinFile[] = "/spine.bin.tmp";
constexpr char tmpTocBinFile[] = "/toc.bin.tmp";
// Buffer size for the buildBookBin streams. 3 buffers x 4KB, transient (freed on
// return); 4KB = 8 SD sectors per transfer, enough to stop the sector-cache thrash.
constexpr size_t BUILD_IO_BUFFER_SIZE = 4096;
// The render task and the main loop both ask for sizes.
std::mutex sizeWindowLock;
std::mutex bookFileLock;

void writeSpineEntryTo(serialization::BufferedFileWriter& file, const BookMetadataCache::SpineEntry& entry) {
  serialization::writeString(file, entry.href);
  serialization::writePod(file, entry.cumulativeSize);
  serialization::writePod(file, entry.tocIndex);
}

void writeTocEntryTo(serialization::BufferedFileWriter& file, const BookMetadataCache::TocEntry& entry) {
  serialization::writeString(file, entry.title);
  serialization::writeString(file, entry.href);
  serialization::writeString(file, entry.anchor);
  serialization::writePod(file, entry.level);
  serialization::writePod(file, entry.spineIndex);
  serialization::writePod(file, entry.nextInSpine);
}

template <typename F>
bool readEntryFrom(F& file, BookMetadataCache::SpineEntry& entry) {
  return serialization::tryReadString(file, entry.href, UINT16_MAX) &&
         serialization::tryReadPod(file, entry.cumulativeSize) && serialization::tryReadPod(file, entry.tocIndex);
}

template <typename F>
bool readEntryFrom(F& file, BookMetadataCache::TocEntry& entry) {
  return serialization::tryReadString(file, entry.title, UINT16_MAX) &&
         serialization::tryReadString(file, entry.href, UINT16_MAX) &&
         serialization::tryReadString(file, entry.anchor, UINT16_MAX) && serialization::tryReadPod(file, entry.level) &&
         serialization::tryReadPod(file, entry.spineIndex) && serialization::tryReadPod(file, entry.nextInSpine);
}

bool readChapterSize(serialization::BufferedFileReader& input, const size_t fileSize, uint32_t& size) {
  uint32_t length;
  int16_t tocIndex;
  return serialization::tryReadPod(input, length) && length <= UINT16_MAX && input.position() <= fileSize &&
         length <= fileSize - input.position() && input.seek(input.position() + length) &&
         serialization::readFields(input, size, tocIndex);
}
}  // namespace

/* ============= WRITING / BUILDING FUNCTIONS ================ */

bool BookMetadataCache::beginWrite() {
  buildMode = true;
  spineCount = 0;
  tocCount = 0;
  LOG_DBG("BMC", "Entering write mode");
  return true;
}

bool BookMetadataCache::beginContentOpfPass() {
  LOG_DBG("BMC", "Beginning content opf pass");

  // Open spine file for writing
  if (!Storage.openFileForWrite("BMC", cachePath + tmpSpineBinFile, spineFile)) {
    return false;
  }
  passOut.emplace(spineFile, BUILD_IO_BUFFER_SIZE);
  return true;
}

bool BookMetadataCache::endContentOpfPass() {
  const bool flushed = passOut && passOut->flush();
  passOut.reset();
  // Explicit close() required: member variable persists beyond function scope
  const bool closed = spineFile.close();
  if (!flushed || !closed) {
    LOG_ERR("BMC", "Failed writing spine tmp file");
  }
  return flushed && closed;
}

bool BookMetadataCache::beginTocPass() {
  LOG_DBG("BMC", "Beginning toc pass");

  if (!Storage.openFileForRead("BMC", cachePath + tmpSpineBinFile, spineFile)) {
    return false;
  }
  if (!Storage.openFileForWrite("BMC", cachePath + tmpTocBinFile, tocFile)) {
    // Explicit close() required: member variable persists beyond function scope
    spineFile.close();
    return false;
  }

  // Even a few dozen chapters otherwise require a full spine scan per TOC link.
  spineHrefIndex = makeUniqueNoThrow<SpineHrefIndexEntry[]>(spineCount);
  if (spineHrefIndex) {
    serialization::BufferedFileReader input(spineFile, BUILD_IO_BUFFER_SIZE);
    SpineEntry entry;
    for (int i = 0; i < spineCount; ++i) {
      if (!readEntryFrom(input, entry)) {
        tocFile.close();
        spineFile.close();
        spineHrefIndex.reset();
        return false;
      }
      spineHrefIndex[i] = {fnvHash64(entry.href), static_cast<uint16_t>(entry.href.size()), static_cast<int16_t>(i)};
    }
    std::sort(spineHrefIndex.get(), spineHrefIndex.get() + spineCount,
              [](const SpineHrefIndexEntry& a, const SpineHrefIndexEntry& b) {
                if (a.hrefHash != b.hrefHash) return a.hrefHash < b.hrefHash;
                if (a.hrefLen != b.hrefLen) return a.hrefLen < b.hrefLen;
                return a.spineIndex < b.spineIndex;
              });
  }
  passOut.emplace(tocFile, BUILD_IO_BUFFER_SIZE);
  return true;
}

bool BookMetadataCache::endTocPass() {
  const bool flushed = passOut && passOut->flush();
  passOut.reset();
  if (!flushed) {
    LOG_ERR("BMC", "Failed writing toc tmp file");
  }
  // Explicit close() required: member variables persist beyond function scope
  const bool closed = tocFile.close();
  spineFile.close();

  spineHrefIndex.reset();

  return flushed && closed;
}

bool BookMetadataCache::endWrite() {
  if (!buildMode) {
    LOG_DBG("BMC", "endWrite called but not in build mode");
    return false;
  }

  buildMode = false;
  LOG_DBG("BMC", "Wrote %d spine, %d TOC entries", spineCount, tocCount);
  return true;
}

bool BookMetadataCache::buildBookBin(const std::string& epubPath, const BookMetadata& metadata, ZipFile* archive) {
  if (metadata.title.size() > UINT16_MAX || metadata.author.size() > UINT16_MAX ||
      metadata.language.size() > UINT16_MAX || metadata.coverItemHref.size() > UINT16_MAX ||
      metadata.textReferenceHref.size() > UINT16_MAX)
    return false;
  HalFile spines, toc, output;
  const auto path = cachePath + bookBinFile;
  const auto tmp = path + ".tmp";
  if (!Storage.openFileForRead("BMC", cachePath + tmpSpineBinFile, spines) ||
      !Storage.openFileForRead("BMC", cachePath + tmpTocBinFile, toc) || !Storage.openFileForWrite("BMC", tmp, output))
    return false;

  bool complete = false;
  ScopedCleanup cleanup{[&] {
    if (complete) return;
    if (output) output.close();
    Storage.remove(tmp.c_str());
  }};

  // Buffered streams for the whole build: every access below is sequential per
  // file, but interleaved ACROSS files, which thrashes SdFat's single shared
  // sector cache when unbuffered (one 512B SD transaction per 4-byte pod --
  // measured 31s for a 1,732-spine omnibus). Three 4KB buffers, freed on return.
  serialization::BufferedFileWriter bookOut(output, BUILD_IO_BUFFER_SIZE);
  serialization::BufferedFileReader spineIn(spines, BUILD_IO_BUFFER_SIZE);
  serialization::BufferedFileReader tocIn(toc, BUILD_IO_BUFFER_SIZE);

  constexpr uint32_t headerASize =
      sizeof(BOOK_CACHE_VERSION) + /* LUT Offset */ sizeof(uint32_t) + sizeof(spineCount) + sizeof(tocCount);
  const uint32_t metadataSize = metadata.title.size() + metadata.author.size() + metadata.language.size() +
                                metadata.coverItemHref.size() + metadata.textReferenceHref.size() +
                                sizeof(uint32_t) * 5;
  const uint32_t lutSize = sizeof(uint32_t) * spineCount + sizeof(uint32_t) * tocCount;
  const uint32_t lutOffset = headerASize + metadataSize;

  // Header A
  serialization::writePod(bookOut, BOOK_CACHE_VERSION);
  serialization::writePod(bookOut, lutOffset);
  serialization::writePod(bookOut, spineCount);
  serialization::writePod(bookOut, tocCount);
  // Metadata
  serialization::writeString(bookOut, metadata.title);
  serialization::writeString(bookOut, metadata.author);
  serialization::writeString(bookOut, metadata.language);
  serialization::writeString(bookOut, metadata.coverItemHref);
  serialization::writeString(bookOut, metadata.textReferenceHref);

  SpineEntry spineEntry;
  for (int i = 0; i < spineCount; i++) {
    const uint32_t pos = spineIn.position();
    if (!readEntryFrom(spineIn, spineEntry)) return false;
    serialization::writePod(bookOut, pos + lutOffset + lutSize);
  }
  const auto spineBytes = static_cast<uint32_t>(spineIn.position());

  auto spineToTocIndex = makeUniqueNoThrow<int16_t[]>(spineCount);
  auto nextToc = makeUniqueNoThrow<int16_t[]>(tocCount);
  if (!spineToTocIndex || !nextToc) return false;
  std::fill_n(spineToTocIndex.get(), spineCount, -1);
  TocEntry tocEntry;
  for (int i = 0; i < tocCount; i++) {
    const uint32_t pos = tocIn.position();
    if (!readEntryFrom(tocIn, tocEntry)) return false;
    serialization::writePod(bookOut, pos + lutOffset + lutSize + spineBytes);
    nextToc[i] = tocEntry.spineIndex;
  }
  // Walk backwards so even interleaved TOC entries link to the next one in the same spine.
  for (int i = tocCount - 1; i >= 0; --i) {
    const int spine = nextToc[i];
    nextToc[i] = spine >= 0 && spine < spineCount ? std::exchange(spineToTocIndex[spine], i) : -1;
  }

  const bool isZip =
      !FsHelpers::hasTxtExtension(std::string_view(epubPath)) && !FsHelpers::hasMarkdownExtension(epubPath);
  ZipFile localZip(epubPath);
  auto& zip = archive ? *archive : localZip;
  std::optional<std::deque<uint32_t>> spineSizes;
  size_t rawSize = 0;
  if (isZip) {
    if (!zip.open()) return false;
    if (spineCount > 1) {
      LOG_DBG("BMC", "Using batch size lookup for %d spine items", spineCount);

      std::deque<ZipFile::SizeTarget> targets;
      spineSizes.emplace(spineCount, 0);
      int matched = 0;

      if (!spineIn.seek(0)) return false;
      for (int i = 0; i < spineCount; i++) {
        if (!readEntryFrom(spineIn, spineEntry)) return false;
        const std::string path = FsHelpers::normalisePath(spineEntry.href);

        ZipFile::SizeTarget t;
        t.hash = ZipFile::fnvHash64(path.c_str(), path.size());
        t.len = static_cast<uint16_t>(path.size());
        t.index = static_cast<uint16_t>(i);
        targets.push_back(t);
        // Targets take 16 B per spine item, so look sizes up 2,048 items at a time.
        if (targets.size() < 2048 && i + 1 < spineCount) continue;

        std::sort(targets.begin(), targets.end(), [](const ZipFile::SizeTarget& a, const ZipFile::SizeTarget& b) {
          return a.hash < b.hash || (a.hash == b.hash && a.len < b.len);
        });
        matched += zip.fillUncompressedSizes(targets, *spineSizes);
        targets.clear();
      }
      LOG_DBG("BMC", "Batch lookup matched %d/%d spine items", matched, spineCount);
    }
  } else {
    HalFile rawFile;
    if (Storage.openFileForRead("BMC", epubPath, rawFile)) {
      rawSize = rawFile.size();
    }
  }

  uint32_t cumSize = 0;
  if (!spineIn.seek(0)) return false;
  int lastSpineTocIndex = -1;
  for (int i = 0; i < spineCount; i++) {
    if (!readEntryFrom(spineIn, spineEntry)) return false;
    spineEntry.tocIndex = spineToTocIndex[i];
    if (spineEntry.tocIndex == -1) {
      if (isZip) {
        LOG_DBG("BMC", "Warning: Could not find TOC entry for spine item %d: %s, using title from last section", i,
                spineEntry.href.c_str());
      }
      spineEntry.tocIndex = lastSpineTocIndex;
    }
    lastSpineTocIndex = spineEntry.tocIndex;

    size_t itemSize = rawSize;
    if (isZip) {
      itemSize = spineSizes ? (*spineSizes)[i] : 0;
      if (itemSize == 0) {
        const std::string path = FsHelpers::normalisePath(spineEntry.href);
        if (!zip.getInflatedFileSize(path.c_str(), &itemSize)) {
          LOG_ERR("BMC", "Warning: Could not get size for spine item: %s", path.c_str());
        }
      }
    }

    if (itemSize > UINT32_MAX - cumSize) return false;
    cumSize += itemSize;
    spineEntry.cumulativeSize = cumSize;
    writeSpineEntryTo(bookOut, spineEntry);
  }
  spineSizes.reset();
  if (isZip) zip.close();

  // Loop through toc entries from toc file writing to book.bin
  if (!tocIn.seek(0)) return false;
  for (int i = 0; i < tocCount; i++) {
    if (!readEntryFrom(tocIn, tocEntry)) return false;
    tocEntry.nextInSpine = nextToc[i];
    writeTocEntryTo(bookOut, tocEntry);
  }

  complete = bookOut.flush() && output.close() && Storage.replaceFile(tmp.c_str(), path.c_str());
  if (!complete) return false;
  LOG_DBG("BMC", "Successfully built book.bin");
  return true;
}

bool BookMetadataCache::cleanupTmpFiles() const {
  const auto spineBinFile = cachePath + tmpSpineBinFile;
  if (Storage.exists(spineBinFile.c_str())) {
    Storage.remove(spineBinFile.c_str());
  }
  const auto tocBinFile = cachePath + tmpTocBinFile;
  if (Storage.exists(tocBinFile.c_str())) {
    Storage.remove(tocBinFile.c_str());
  }
  return true;
}

void BookMetadataCache::createSpineEntry(const std::string& href) {
  if (!buildMode || !spineFile || !passOut) {
    LOG_DBG("BMC", "createSpineEntry called but not in build mode");
    return;
  }

  // Cross-references in book.bin are signed 16-bit indices.
  if (spineCount > INT16_MAX || href.size() > UINT16_MAX) {
    passOut.reset();
    return;
  }
  const SpineEntry entry(href, 0, -1);
  writeSpineEntryTo(*passOut, entry);
  spineCount++;
}

void BookMetadataCache::createTocEntry(const std::string& title, const std::string& href, const std::string& anchor,
                                       const uint8_t level) {
  if (!buildMode || !tocFile || !spineFile || !passOut) {
    LOG_DBG("BMC", "createTocEntry called but not in build mode");
    return;
  }

  if (tocCount > INT16_MAX || href.size() > UINT16_MAX || anchor.size() > UINT16_MAX || title.size() > UINT16_MAX) {
    passOut.reset();
    return;
  }
  int16_t spineIndex = -1;

  if (spineHrefIndex) {
    uint64_t targetHash = fnvHash64(href);
    uint16_t targetLen = static_cast<uint16_t>(href.size());

    const auto* end = spineHrefIndex.get() + spineCount;
    const auto* it = std::lower_bound(
        spineHrefIndex.get(), spineHrefIndex.get() + spineCount, SpineHrefIndexEntry{targetHash, targetLen, 0},
        [](const SpineHrefIndexEntry& a, const SpineHrefIndexEntry& b) {
          return a.hrefHash < b.hrefHash || (a.hrefHash == b.hrefHash && a.hrefLen < b.hrefLen);
        });
    if (it != end && it->hrefHash == targetHash && it->hrefLen == targetLen) spineIndex = it->spineIndex;

    if (spineIndex == -1) {
      LOG_DBG("BMC", "createTocEntry: Could not find spine item for TOC href %s", href.c_str());
    }
  } else {
    // If the index allocation failed, fall back to matching one link at a time.
    if (!spineFile.seek(0)) {
      passOut.reset();
      return;
    }
    SpineEntry spineEntry;
    for (int i = 0; i < spineCount; i++) {
      if (!readEntryFrom(spineFile, spineEntry)) {
        passOut.reset();
        return;
      }
      if (spineEntry.href == href) {
        spineIndex = static_cast<int16_t>(i);
        break;
      }
    }
    if (spineIndex == -1) {
      LOG_DBG("BMC", "createTocEntry: Could not find spine item for TOC href %s", href.c_str());
    }
  }

  // Tools that pre-hyphenate a book (Calibre's "Insert soft hyphens") also add U+00AD to the
  // nav document's titles. A title is drawn as stored, and the fonts draw U+00AD as a hyphen.
  // Removed before composing, so a base letter and its mark on either side of one still combine.
  std::string storedTitle = title;
  for (size_t pos = 0; (pos = storedTitle.find("\xC2\xAD", pos)) != std::string::npos;) storedTitle.erase(pos, 2);
  // Compose the title to NFC at index time so the cache stores precomposed glyphs;
  // device fonts have no combining-mark positioning, so NFD titles render broken.
  storedTitle = utf8ComposeNfc(storedTitle);
  const TocEntry entry(std::move(storedTitle), href, anchor, level, spineIndex);
  writeTocEntryTo(*passOut, entry);
  tocCount++;
}

/* ============= READING / LOADING FUNCTIONS ================ */

bool BookMetadataCache::readProgressSizes(const std::string& cachePath, uint16_t spine, uint32_t& before,
                                          uint32_t& through, uint32_t& total, uint32_t& first) {
  HalFile file;
  if (!Storage.openFileForRead("BMC", cachePath + bookBinFile, file)) return false;
  const uint64_t size = file.size();
  uint8_t version = 0;
  uint32_t lut = 0;
  uint16_t count = 0, toc = 0;
  // Versions 11 and 12 have identical spine records, so progress survives until the book is reopened.
  if (!serialization::tryReadPod(file, version) ||
      (version < FIRST_COMPATIBLE_SPINE_VERSION || version > BOOK_CACHE_VERSION) ||
      !serialization::tryReadPod(file, lut) || !serialization::tryReadPod(file, count) ||
      !serialization::tryReadPod(file, toc) || !count || spine > count || lut > size)
    return false;
  // Validate length-prefixed header strings without allocating them.
  for (int i = 0; i < 5; ++i) {
    uint32_t length = 0;
    if (file.position() > lut || lut - file.position() < sizeof(length) || !serialization::tryReadPod(file, length) ||
        length > lut - file.position() || !file.seek(file.position() + length))
      return false;
  }
  const uint64_t start = uint64_t(lut) + (uint32_t(count) + toc) * sizeof(uint32_t);
  if (file.position() != lut || start > size) return false;
  const auto readSize = [&](uint16_t index, uint32_t& value) {
    uint32_t pos = 0, length = 0;
    if (!file.seek(lut + uint32_t(index) * sizeof(uint32_t)) || !serialization::tryReadPod(file, pos) || pos < start ||
        pos > size || size - pos < 10 || !file.seek(pos) || !serialization::tryReadPod(file, length) ||
        length > size - pos - 10)
      return false;
    // The next LUT entry (including the first TOC entry) bounds this record.
    const uint64_t end = uint64_t(pos) + 10 + length;
    if (uint32_t(index) + 1 < uint32_t(count) + toc) {
      uint32_t next = 0;
      if (!file.seek(lut + uint32_t(index + 1) * sizeof(uint32_t)) || !serialization::tryReadPod(file, next) ||
          next != end)
        return false;
    } else if (end != size)
      return false;
    if (!index && pos != start) return false;
    return file.seek(uint64_t(pos) + sizeof(length) + length) && serialization::tryReadPod(file, value);
  };
  if (!readSize(0, first) || !readSize(count - 1, total) || !total || first > total) return false;
  if (spine == count) {
    before = through = total;
    return true;
  }
  before = 0;
  return (!spine || readSize(spine - 1, before)) && readSize(spine, through) && before <= through && through <= total &&
         (!spine || first <= before);
}

bool BookMetadataCache::load(bool* tocOnlyUpgrade) {
  std::lock_guard<std::mutex> lock(bookFileLock);
  loaded = false;
  if (tocOnlyUpgrade) *tocOnlyUpgrade = false;
  if (!Storage.openFileForRead("BMC", cachePath + bookBinFile, bookFile)) {
    return false;
  }

  const auto rejectCache = [&] {
    // Explicit close() required: member variable persists beyond function scope
    bookFile.close();
    return false;
  };
  const size_t fileSize = bookFile.size();
  serialization::BufferedFileReader input(bookFile, std::min(fileSize, BUILD_IO_BUFFER_SIZE));
  uint8_t version;
  if (!serialization::readFields(input, version, lutOffset, spineCount, tocCount) || lutOffset > fileSize ||
      (version < FIRST_COMPATIBLE_SPINE_VERSION || version > BOOK_CACHE_VERSION))
    return rejectCache();
  const size_t limit = std::min<uint32_t>(lutOffset, UINT16_MAX);
  if (!serialization::tryReadString(input, coreMetadata.title, limit) ||
      !serialization::tryReadString(input, coreMetadata.author, limit) ||
      !serialization::tryReadString(input, coreMetadata.language, limit) ||
      !serialization::tryReadString(input, coreMetadata.coverItemHref, limit) ||
      !serialization::tryReadString(input, coreMetadata.textReferenceHref, limit) || input.position() != lutOffset)
    return rejectCache();

  // Spine entries follow the LUTs in index order; keep every SIZE_WINDOW-th cumulative size.
  const uint32_t lutSize = (static_cast<uint32_t>(spineCount) + tocCount) * sizeof(uint32_t);
  if (lutSize > fileSize - lutOffset || !input.seek(lutOffset + lutSize)) return rejectCache();
  if (version != BOOK_CACHE_VERSION) {
    if (tocOnlyUpgrade) *tocOnlyUpgrade = true;
    return rejectCache();
  }
  windowStarts.clear();
  bookSize = 0;
  windowFirst = -1;
  windowStarts.reserve((spineCount + SIZE_WINDOW - 1) / SIZE_WINDOW);
  for (uint16_t i = 0; i < spineCount; i++) {
    if (i % SIZE_WINDOW == 0) windowStarts.push_back(bookSize);
    const uint32_t before = bookSize;
    if (!readChapterSize(input, fileSize, bookSize) || bookSize < before) return rejectCache();
  }

  loaded = true;
  LOG_DBG("BMC", "Loaded cache data: %d spine, %d TOC entries", spineCount, tocCount);
  return true;
}

uint32_t BookMetadataCache::getCumulativeSize(const int index) const {
  if (!loaded || index < 0 || index >= spineCount) {
    return 0;
  }
  // Window edges come from RAM, so a page at a window's first item does not read the one before.
  if (index == spineCount - 1) return bookSize;
  const int first = index / SIZE_WINDOW * SIZE_WINDOW;
  if (index - first == SIZE_WINDOW - 1) return windowStarts[index / SIZE_WINDOW + 1];
  std::lock_guard<std::mutex> lock(sizeWindowLock);
  // A failed read answers the total before the window.
  if (windowFirst != first && !fillWindow(first)) return windowStarts[index / SIZE_WINDOW];
  return window[index - first];
}

bool BookMetadataCache::fillWindow(const int first) const {
  windowFirst = -1;
  // Own handle: getSpineEntry() moves bookFile.
  HalFile file;
  uint32_t pos = 0;
  if (!Storage.openFileForRead("BMC", cachePath + bookBinFile, file) ||
      !file.seek(lutOffset + sizeof(uint32_t) * first) || !serialization::tryReadPod(file, pos) || !file.seek(pos))
    return false;
  const size_t size = file.size();
  serialization::BufferedFileReader input(file, 2048);
  bool ok = true;
  for (int i = 0; ok && i < SIZE_WINDOW && first + i < spineCount; i++) {
    ok = readChapterSize(input, size, window[i]);
  }
  if (ok) windowFirst = first;
  return ok;
}

int BookMetadataCache::getSpineIndexForSize(const uint32_t size) const {
  if (!loaded || spineCount == 0 || size > bookSize) return -1;
  // windowStarts[w] is the total through item w * SIZE_WINDOW - 1, so the answer lies in the window
  // before the first start that reaches `size`. Its last total comes from RAM and always reaches it.
  const auto next = std::lower_bound(windowStarts.begin() + 1, windowStarts.end(), size);
  const int first = static_cast<int>(next - windowStarts.begin() - 1) * SIZE_WINDOW;
  const int last = std::min<int>(spineCount, first + SIZE_WINDOW) - 1;
  std::lock_guard<std::mutex> lock(sizeWindowLock);
  // One refill attempt; on failure every total in the window falls back below `size`, as before.
  if (windowFirst != first && !fillWindow(first)) return last;
  for (int i = first; i < last; i++) {
    if (window[i - first] >= size) return i;
  }
  return last;
}

BookMetadataCache::SpineEntry BookMetadataCache::getSpineEntry(const int index) {
  if (!loaded) {
    LOG_ERR("BMC", "getSpineEntry called but cache not loaded");
    return {};
  }

  if (index < 0 || index >= static_cast<int>(spineCount)) {
    LOG_ERR("BMC", "getSpineEntry index %d out of range", index);
    return {};
  }

  return readEntry<SpineEntry>(index);
}

BookMetadataCache::TocEntry BookMetadataCache::getTocEntry(const int index) {
  if (!loaded) {
    LOG_ERR("BMC", "getTocEntry called but cache not loaded");
    return {};
  }

  if (index < 0 || index >= static_cast<int>(tocCount)) {
    LOG_ERR("BMC", "getTocEntry index %d out of range", index);
    return {};
  }

  auto entry = readEntry<TocEntry>(spineCount + index);
  if (entry.nextInSpine <= index || entry.nextInSpine >= tocCount) entry.nextInSpine = -1;
  if (entry.spineIndex >= static_cast<int>(spineCount)) entry.spineIndex = -1;
  return entry;
}

template <typename Entry>
Entry BookMetadataCache::readEntry(const uint32_t index) {
  std::lock_guard<std::mutex> lock(bookFileLock);
  // Read adjacent offsets together, then fetch just this record in one read for typical titles.
  const uint32_t count = spineCount + tocCount;
  const size_t size = bookFile.size();
  uint32_t offsets[2] = {0, static_cast<uint32_t>(size)};
  const size_t bytes = index + 1 < count ? sizeof(offsets) : sizeof(offsets[0]);
  if (!bookFile.seek(lutOffset + index * sizeof(uint32_t)) ||
      static_cast<size_t>(bookFile.read(offsets, bytes)) != bytes ||
      offsets[0] < lutOffset + count * sizeof(uint32_t) || offsets[0] >= offsets[1] || offsets[1] > size ||
      !bookFile.seek(offsets[0]))
    return {};
  serialization::BufferedFileReader input(bookFile, std::min<uint32_t>(offsets[1] - offsets[0], 512));
  Entry entry;
  if (!readEntryFrom(input, entry) || input.position() != offsets[1]) return {};
  return entry;
}

std::vector<std::string> BookMetadataCache::getTocAnchors(const int spine) {
  std::vector<std::string> anchors;
  size_t remainingBytes = 64 * 1024;
  for (int i = getSpineEntry(spine).tocIndex; i >= 0 && i < tocCount;) {
    auto entry = getTocEntry(i);
    if (entry.spineIndex != spine) break;
    if (!entry.anchor.empty()) {
      if (anchors.size() >= 1024 || entry.anchor.size() > remainingBytes) break;
      remainingBytes -= entry.anchor.size();
      anchors.push_back(std::move(entry.anchor));
    }
    if (entry.nextInSpine <= i) break;
    i = entry.nextInSpine;
  }
  std::sort(anchors.begin(), anchors.end());
  return anchors;
}

int BookMetadataCache::findSpinePath(const std::string& path) {
  if (path.empty()) return -1;
  const auto name = path.substr(path.rfind('/') + 1);
  int match = -1;
  bool ambiguous = false;
  for (int i = 0; i < spineCount; ++i) {
    const auto href = getSpineEntry(i).href;
    if (href == path) return i;
    if (href.compare(href.rfind('/') + 1, std::string::npos, name) == 0) {
      if (match >= 0) ambiguous = true;
      match = i;
    }
  }
  return ambiguous ? -1 : match;
}
