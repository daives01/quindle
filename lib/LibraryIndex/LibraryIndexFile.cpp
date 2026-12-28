#include "LibraryIndexFile.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>
#include <mutex>

#include "LibraryText.h"

namespace library {

namespace {
std::mutex cacheMutex;
uint32_t generation = 0;
}  // namespace
LibraryIndexFile::Snapshot LibraryIndexFile::idle;

void LibraryIndexFile::invalidateCache() {
  std::lock_guard<std::mutex> lock(cacheMutex);
  ++generation;
  idle = {};
}

bool LibraryIndexFile::openCached(const char* path) { return openImpl(path, false, true); }

void LibraryIndexFile::cacheFile(const char* path) {
  if (head.selfSize > 1536 * 1024 || head.folderCount > CLIX_MAX_RECORDS) return;
  snapshot.modified = file.modificationTime();
  snapshot.pathHash = clixPathHash(path, strlen(path));
  {
    std::lock_guard<std::mutex> lock(cacheMutex);
    snapshot.generation = generation;
    if (idle.bytes && idle.modified == snapshot.modified && idle.pathHash == snapshot.pathHash &&
        memcmp(idle.bytes.get(), &head, sizeof(head)) == 0) {
      snapshot = std::move(idle);
    } else {
      idle = {};
      static uint32_t nextId = 0;
      snapshot.id = ++nextId;
    }
  }
  if (cached()) {
    file.close();
    return;
  }
  auto bytes = HalMemory::allocatePsram(head.selfSize + sizeof(uint32_t) * head.folderCount);
  if (!bytes) return;
  memcpy(bytes.get(), &head, sizeof(head));
  for (size_t at = sizeof(head); at < head.selfSize;) {
    const size_t n = std::min<size_t>(16384, head.selfSize - at);
    if (file.read(bytes.get() + at, n) != static_cast<int>(n)) return;
    at += n;
  }
  uint32_t at = head.folderStart;
  const uint32_t end = at + head.folderLen;
  for (size_t i = 0; i < head.folderCount; ++i) {
    if (at >= end || !bytes[at] || bytes[at] >= end - at) return;
    memcpy(bytes.get() + head.selfSize + i * sizeof(at), &at, sizeof(at));
    at += 1 + bytes[at];
  }
  snapshot.bytes = std::move(bytes);
  file.close();
}

LibraryIndexFile::~LibraryIndexFile() { close(); }

bool LibraryIndexFile::open(const char* path) { return openImpl(path, false, false); }

bool LibraryIndexFile::openForReconciliation(const char* path) { return openImpl(path, true, true); }

bool LibraryIndexFile::openImpl(const char* path, const bool acceptStaleFold, const bool cache) {
  close();
  readFailed = false;
  if (!Storage.openFileForRead("LIBIDX", path, file)) {
    readFailed = true;
    return false;
  }

  if (file.read(&head, sizeof(head)) != static_cast<int>(sizeof(head))) {
    readFailed = true;
    lastValidity = ClixValidity::SizeMismatch;
    file.close();
    return false;
  }

  lastValidity =
      acceptStaleFold ? validateHeaderStructure(head, file.fileSize64()) : validateHeader(head, file.fileSize64());
  if (lastValidity != ClixValidity::Ok) {
    LOG_INF("LIBIDX", "index rejected: %s", clixValidityName(lastValidity));
    file.close();
    return false;
  }
  if (cache) {
    cacheFile(path);
    if (!cached()) {
      windows = HalMemory::allocatePsram(2 * WINDOW_SIZE);
      windowStart[0] = windowStart[1] = UINT32_MAX;
    }
  }
  opened = true;
  return true;
}

void LibraryIndexFile::close() {
  if (file.isOpen()) file.close();
  if (cached()) {
    std::lock_guard<std::mutex> lock(cacheMutex);
    if (snapshot.generation == generation)
      idle = std::move(snapshot);
    else
      snapshot = {};
  }
  windows.reset();
  opened = false;
}

bool LibraryIndexFile::readAt(const uint32_t offset, void* dst, const size_t len) {
  if (!opened) return false;
  if (offset > head.selfSize || len > head.selfSize - offset) {
    readFailed = true;
    return false;
  }
  if (cached()) {
    memcpy(dst, snapshot.bytes.get() + offset, len);
    return true;
  }
  // Search alternates between records and the name blob. Keep one block of each.
  if (windows && len <= WINDOW_SIZE) {
    const size_t slot = offset >= head.nameStart;
    auto& start = windowStart[slot];
    auto* buffer = windows.get() + slot * WINDOW_SIZE;
    auto* out = static_cast<uint8_t*>(dst);
    for (size_t copied = 0; copied < len;) {
      const uint32_t at = offset + copied;
      const uint32_t block = at - at % WINDOW_SIZE;
      if (start != block) {
        start = UINT32_MAX;
        const size_t size = std::min<size_t>(WINDOW_SIZE, head.selfSize - block);
        if (!file.seekSet(block) || file.read(buffer, size) != static_cast<int>(size)) {
          readFailed = true;
          return false;
        }
        start = block;
      }
      const size_t count = std::min<size_t>(len - copied, WINDOW_SIZE - (at - start));
      memcpy(out + copied, buffer + (at - start), count);
      copied += count;
    }
    return true;
  }
  if (!file.seekSet(offset) || file.read(dst, len) != static_cast<int>(len)) {
    readFailed = true;
    return false;
  }
  return true;
}

uint16_t LibraryIndexFile::rowCount(const SortOrder order) const {
  if (!opened) return 0;
  return order == SortOrder::SeriesAsc || order == SortOrder::SeriesDesc ? head.seriesCount : head.bookCount;
}

uint16_t LibraryIndexFile::ordinalForRow(const SortOrder order, const uint16_t row) {
  constexpr uint16_t NONE = 0xFFFF;
  if (row >= rowCount(order)) return NONE;

  switch (order) {
    case SortOrder::TitleAsc:
      // The record section IS in title order, so this costs no storage and no
      // read at all.
      return row;
    case SortOrder::TitleDesc:
      return static_cast<uint16_t>(head.bookCount - 1 - row);
    case SortOrder::AuthorAsc:
    case SortOrder::AuthorDesc: {
      const uint16_t k = order == SortOrder::AuthorAsc ? row : static_cast<uint16_t>(head.bookCount - 1 - row);
      uint16_t ordinal = NONE;
      return readAt(authorOrderOffset(head, k), &ordinal, sizeof(ordinal)) && ordinal < head.bookCount ? ordinal : NONE;
    }
    case SortOrder::RecentAsc:
    case SortOrder::RecentDesc: {
      // arrivalOrder runs oldest first, so both directions share one on-disk
      // permutation.
      const uint16_t k = order == SortOrder::RecentAsc ? row : static_cast<uint16_t>(head.bookCount - 1 - row);
      uint16_t ordinal = NONE;
      return readAt(arrivalOrderOffset(head, k), &ordinal, sizeof(ordinal)) && ordinal < head.bookCount ? ordinal
                                                                                                        : NONE;
    }
    case SortOrder::SeriesAsc:
    case SortOrder::SeriesDesc: {
      const uint16_t k = order == SortOrder::SeriesAsc ? row : static_cast<uint16_t>(head.seriesCount - 1 - row);
      uint16_t ordinal = NONE;
      return readAt(seriesOrderOffset(head, k), &ordinal, sizeof(ordinal)) && ordinal < head.bookCount ? ordinal : NONE;
    }
  }
  return NONE;
}

bool LibraryIndexFile::recentRowsFor(const BookIdentity* books, const size_t count, uint16_t* outRows) {
  constexpr uint16_t NONE = 0xFFFF;
  for (size_t i = 0; i < count; i++) outRows[i] = NONE;
  if (!opened || count == 0 || count > MAX_IDENTITY_LOOKUPS || head.bookCount == 0) return opened;

  constexpr size_t CHUNK_RECORDS = 32;  // 4096 bytes, the aligned-tile size
  auto chunk = makeUniqueNoThrow<uint8_t[]>(CHUNK_RECORDS * sizeof(ClixRecord));
  if (!chunk) {
    LOG_ERR("LIBIDX", "OOM: %u-byte lookup chunk", static_cast<unsigned>(CHUNK_RECORDS * sizeof(ClixRecord)));
    return false;
  }

  // Pass 1: record section, matching sizes in the chunk and confirming the few
  // size hits against the stored path hash.
  uint16_t ordinals[MAX_IDENTITY_LOOKUPS];
  for (size_t i = 0; i < count; i++) ordinals[i] = NONE;
  size_t unresolved = count;
  for (uint16_t base = 0; base < head.bookCount && unresolved > 0; base += CHUNK_RECORDS) {
    const uint16_t batch = std::min<uint16_t>(CHUNK_RECORDS, head.bookCount - base);
    if (!readAt(recordOffset(head, base), chunk.get(), batch * sizeof(ClixRecord))) return false;
    for (uint16_t r = 0; r < batch && unresolved > 0; r++) {
      // memcpy, not a cast: the chunk buffer has no alignment guarantee for the
      // record's 32-bit fields.
      ClixRecord record;
      memcpy(&record, chunk.get() + r * sizeof(ClixRecord), sizeof(ClixRecord));
      uint64_t hash = 0;
      bool hashRead = false;
      for (size_t i = 0; i < count; i++) {
        if (ordinals[i] != NONE) continue;
        // Size 0 means the caller could not stat the file (the index handle
        // may be the only reader the card allows); the hash alone decides.
        if (books[i].fileSize != 0 && books[i].fileSize != record.fileSize) continue;
        if (!hashRead) {
          if (record.nameOff > head.nameLen) break;  // unvalidated record; skip it
          if (!readPathHash(record, hash)) return false;
          hashRead = true;
        }
        if (books[i].pathHash == hash) {
          ordinals[i] = base + r;
          unresolved--;
        }
      }
    }
  }

  // Pass 2: arrival permutation, translating matched ordinals to ascending
  // rows.
  for (uint16_t base = 0; base < head.bookCount && unresolved < count; base += CHUNK_RECORDS * 2) {
    const uint16_t batch = std::min<uint16_t>(CHUNK_RECORDS * 2, head.bookCount - base);
    if (!readAt(arrivalOrderOffset(head, base), chunk.get(), batch * sizeof(uint16_t))) return false;
    for (uint16_t k = 0; k < batch; k++) {
      uint16_t ordinal;
      memcpy(&ordinal, chunk.get() + k * sizeof(uint16_t), sizeof(uint16_t));
      for (size_t i = 0; i < count; i++) {
        if (ordinals[i] != NONE && ordinals[i] == ordinal) outRows[i] = base + k;
      }
    }
  }
  return true;
}

bool LibraryIndexFile::readRecord(const uint16_t ordinal, ClixRecord& out) {
  if (!opened || ordinal >= head.bookCount) return false;
  if (!readAt(recordOffset(head, ordinal), &out, sizeof(out))) return false;

  // Clamp here, at the single point every record enters the program. These
  // lengths come off an SD card that the user can write to and that can rot: a
  // foldLen of 255 against a 96-byte field sends a string_view 159 bytes past the
  // end of the record, and callers build views from them without looking. Fixing
  // it at each call site would mean fixing it again at the next one.
  out.foldLen = static_cast<uint8_t>(std::min<size_t>(out.foldLen, CLIX_FOLD_BYTES));
  out.authorKeyLen = static_cast<uint8_t>(std::min<size_t>(out.authorKeyLen, CLIX_AUTHOR_KEY_BYTES));
  if (out.metadataStatus > CLIX_METADATA_FAILED) return false;
  // nameOff is u32 and every reader adds a length to it before comparing against
  // the section size. A forged value near the top of the range wraps that sum and
  // passes the bounds check it was supposed to fail, so it is rejected here
  // instead — the one place that can, before any arithmetic touches it.
  if (out.nameOff > head.nameLen) {
    out.nameLen = 0;
    out.nameOff = 0;
  }
  return true;
}

bool LibraryIndexFile::readName(const ClixRecord& record, std::string& out) {
  out.clear();
  if (!opened || record.nameLen == 0) return false;
  if (record.nameOff > head.nameLen || sizeof(uint64_t) > head.nameLen - record.nameOff ||
      record.nameLen > head.nameLen - record.nameOff - sizeof(uint64_t))
    return false;
  out.resize(record.nameLen);
  return readAt(head.nameStart + record.nameOff + sizeof(uint64_t), out.data(), record.nameLen);
}

bool LibraryIndexFile::readPathHash(const ClixRecord& record, uint64_t& out) {
  out = 0;
  if (!opened) return false;
  if (record.nameOff > head.nameLen || sizeof(out) > head.nameLen - record.nameOff) {
    readFailed = true;
    return false;
  }
  return readAt(head.nameStart + record.nameOff, &out, sizeof(out));
}

bool LibraryIndexFile::readBlobField(const ClixRecord& record, const uint8_t field, std::string& out) {
  out.clear();
  if (!opened || record.nameLen == 0) return false;
  if (record.nameOff > head.nameLen || sizeof(uint64_t) > head.nameLen - record.nameOff ||
      record.nameLen > head.nameLen - record.nameOff - sizeof(uint64_t))
    return false;

  uint32_t at = record.nameOff + sizeof(uint64_t) + record.nameLen;
  for (uint8_t i = 0; i <= field; i++) {
    if (at >= head.nameLen) return false;
    uint8_t len = 0;
    if (!readAt(head.nameStart + at, &len, sizeof(len))) return false;
    ++at;
    if (len > head.nameLen - at) return false;
    if (i == field) {
      out.resize(len);
      return len == 0 || readAt(head.nameStart + at, out.data(), len);
    }
    at += len;
  }
  return false;
}

bool LibraryIndexFile::readAuthor(const ClixRecord& record, std::string& out) {
  return readBlobField(record, 0, out) && !out.empty();
}

// The book's own title, after the name and the author. Absent (length 0) for a
// book that never told us one, in which case the caller shows the filename.
bool LibraryIndexFile::readTitle(const ClixRecord& record, std::string& out) {
  return readBlobField(record, 1, out) && !out.empty();
}

bool LibraryIndexFile::readSourceAuthor(const ClixRecord& record, std::string& out) {
  return readBlobField(record, 2, out);
}

bool LibraryIndexFile::readSeries(const ClixRecord& record, std::string& series, int32_t& number) {
  number = CLIX_NO_SERIES_NUMBER;
  if (!readSeriesName(record, series)) return false;
  std::string bytes;
  if (readBlobField(record, 4, bytes) && bytes.size() == sizeof(number)) memcpy(&number, bytes.data(), sizeof(number));
  return true;
}

bool LibraryIndexFile::nextInSeries(const std::string& path, std::string& nextPath, std::string& nextTitle) {
  const uint64_t wanted = clixPathHash(path.data(), path.size());
  std::string series;
  std::string other;
  int32_t number = CLIX_NO_SERIES_NUMBER;
  bool found = false;
  for (uint16_t row = 0; row < rowCount(SortOrder::SeriesAsc); row++) {
    ClixRecord record{};
    if (!readRecord(ordinalForRow(SortOrder::SeriesAsc, row), record)) return false;
    if (!found) {
      uint64_t hash = 0;
      if (!readPathHash(record, hash)) return false;
      if (hash != wanted) continue;
      if (!readSeries(record, series, number) || number == CLIX_NO_SERIES_NUMBER) return false;
      series = fold(series);
      found = true;
      continue;
    }
    int32_t otherNumber = CLIX_NO_SERIES_NUMBER;
    if (!readSeries(record, other, otherNumber) || fold(other) != series) return false;
    // Another copy of the same volume is not the next one.
    if (otherNumber == number) continue;
    if (otherNumber == CLIX_NO_SERIES_NUMBER || !readPath(record, nextPath)) return false;
    if (!readTitle(record, nextTitle)) readName(record, nextTitle);
    return true;
  }
  return false;
}

bool LibraryIndexFile::readPath(const ClixRecord& record, std::string& out) {
  out.clear();
  if (!opened || record.folderId >= head.folderCount) return false;

  uint32_t offset = head.folderStart;
  if (cached())
    memcpy(&offset, snapshot.bytes.get() + head.selfSize + record.folderId * sizeof(offset), sizeof(offset));
  const uint32_t folderEnd = head.folderStart + head.folderLen;
  for (uint16_t i = cached() ? record.folderId : 0; i <= record.folderId; i++) {
    if (offset >= folderEnd) return false;
    uint8_t pathLen = 0;
    if (!readAt(offset, &pathLen, sizeof(pathLen)) || pathLen == 0) return false;
    if (pathLen > folderEnd - offset - 1u) return false;
    if (i == record.folderId) {
      std::string dir(pathLen, '\0');
      if (!readAt(offset + 1, dir.data(), pathLen)) return false;
      std::string name;
      if (!readName(record, name)) return false;
      out = joinLibraryPath(dir, name);
      return true;
    }
    offset += 1u + pathLen;
    if (offset >= folderEnd) return false;
  }
  return false;
}

}  // namespace library
