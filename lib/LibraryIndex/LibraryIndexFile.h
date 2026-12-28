#pragma once

#include <HalMemory.h>
#include <HalStorage.h>

#include <cstdint>
#include <string>

#include "LibraryFormat.h"

namespace library {

enum class SortOrder : uint8_t {
  // "Recent" orders by file modification time (arrival on the card), oldest
  // first in Asc; firstSeen breaks ties for filesystems without timestamps.
  RecentAsc,
  RecentDesc,
  TitleAsc,
  TitleDesc,
  AuthorAsc,
  AuthorDesc,
  // Books in a series only: by series name, then by place in the series.
  SeriesAsc,
  SeriesDesc,
};

// One book to locate in the index: the complete-path hash (clixPathHash) is
// the identity; fileSize, when nonzero, is a cheap in-record prefilter that
// avoids reading the hash blob for most records. Zero means size unknown and
// every record's hash is checked.
struct BookIdentity {
  uint64_t pathHash;
  uint32_t fileSize;
};

class LibraryIndexFile {
 public:
  LibraryIndexFile() = default;
  ~LibraryIndexFile();
  LibraryIndexFile(const LibraryIndexFile&) = delete;
  LibraryIndexFile& operator=(const LibraryIndexFile&) = delete;

  // Open and validate. Log the reason if validation fails.
  bool open(const char* path);
  bool openCached(const char* path);
  static void invalidateCache();
  uint32_t snapshotId() const { return cached() ? snapshot.id : 0; }
  bool cached() const { return snapshot.bytes != nullptr; }
  // Accept an otherwise valid stale fold so a rebuild can preserve arrival
  // history without exposing stale sort/search keys to the browser.
  bool openForReconciliation(const char* path);
  void close();
  bool isOpen() const { return opened; }
  bool ioFailed() const { return readFailed; }

  const ClixHeader& header() const { return head; }
  uint16_t bookCount() const { return opened ? head.bookCount : 0; }
  // Rows in `order`. Fewer than bookCount() for the series orders.
  uint16_t rowCount(SortOrder order) const;
  bool truncated() const { return opened && (head.flags & CLIX_FLAG_TRUNCATED) != 0; }
  bool ranksDegraded() const { return opened && (head.flags & CLIX_FLAG_RANKS_DEGRADED) != 0; }
  bool dedupDegraded() const { return opened && (head.flags & CLIX_FLAG_DEDUP_DEGRADED) != 0; }

  // Record ordinal of the row at display position `row` in `order`. Returns
  // 0xFFFF when out of range, which callers treat as "no such row" rather than
  // indexing anyway.
  uint16_t ordinalForRow(SortOrder order, uint16_t row);

  // Display rows (RecentAsc space) of up to MAX_IDENTITY_LOOKUPS books, 0xFFFF
  // for books not in the index. One chunked pass over the record section plus
  // one over the arrival permutation, so cost is bounded by the library, not by
  // `count` — callers batch their lookups instead of calling per book.
  static constexpr size_t MAX_IDENTITY_LOOKUPS = 16;
  bool recentRowsFor(const BookIdentity* books, size_t count, uint16_t* outRows);

  bool readRecord(uint16_t ordinal, ClixRecord& out);
  // Persisted complete-path fingerprint used by rebuild reconciliation.
  bool readPathHash(const ClixRecord& record, uint64_t& out);

  // Display basename, exactly as it sits on the card. This is the only string
  // the UI draws, and it is never shortened on disk.
  bool readName(const ClixRecord& record, std::string& out);
  // The author the build settled on, stored right after the name. Reading it
  // rather than re-deriving it from the name is what makes the metadata pass and
  // the spelling harmonisation visible: neither survives a filename that no
  // longer carries "Title - Author".
  bool readAuthor(const ClixRecord& record, std::string& out);
  bool readTitle(const ClixRecord& record, std::string& out);
  // Cleaned author spelling before the library-wide spelling vote. Empty is a
  // valid value, so success is independent of `out.empty()`.
  bool readSourceAuthor(const ClixRecord& record, std::string& out);

  // False when the book is in no series. `number` is CLIX_NO_SERIES_NUMBER when unknown.
  bool readSeriesName(const ClixRecord& record, std::string& series) {
    return readBlobField(record, 3, series) && !series.empty();
  }
  bool readSeries(const ClixRecord& record, std::string& series, int32_t& number);
  // The book that follows `path` in its series, or false.
  bool nextInSeries(const std::string& path, std::string& nextPath, std::string& nextTitle);

  // Absolute path of the book, rebuilt from its folder record.
  bool readPath(const ClixRecord& record, std::string& out);

 private:
  void cacheFile(const char* path);
  bool openImpl(const char* path, bool acceptStaleFold, bool cache);
  bool readAt(uint32_t offset, void* dst, size_t len);
  bool readBlobField(const ClixRecord& record, uint8_t field, std::string& out);

  // Screens take turns owning the buffer. Invalidation never frees an active reader.
  struct Snapshot {
    HalMemory::PsramBuffer bytes;
    uint64_t pathHash = 0;
    uint32_t modified = 0;
    uint32_t generation = 0;
    uint32_t id = 0;
  };
  static Snapshot idle;
  Snapshot snapshot;
  static constexpr size_t WINDOW_SIZE = 4096;
  HalMemory::PsramBuffer windows;
  uint32_t windowStart[2]{};
  HalFile file;
  ClixHeader head{};
  bool opened = false;
  bool readFailed = false;
  ClixValidity lastValidity = ClixValidity::BadMagic;
};

}  // namespace library
