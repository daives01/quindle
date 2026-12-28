#pragma once

#include <HalMemory.h>
#include <HalStorage.h>

#include <algorithm>
#include <optional>

// The two uint32_t tables are separated on disk by anchors and paragraph/list offsets.
class SectionPageTable {
  HalMemory::PsramBuffer buffer;
  uint16_t count = 0;

  bool allocate(uint16_t pages) {
    buffer.reset();
    count = 0;
    if (!pages) return false;
    buffer = HalMemory::allocatePsram(2 * pages * sizeof(uint32_t));
    if (!buffer) return false;
    count = pages;
    return true;
  }
  uint32_t* positions() const { return reinterpret_cast<uint32_t*>(buffer.get()); }
  uint32_t* starts() const { return positions() + count; }

 public:
  void load(HalFile& file, uint16_t pages, uint32_t pageTable, uint32_t visibleTable, uint32_t headerSize) {
    if (!allocate(pages)) return;
    const size_t bytes = pages * sizeof(uint32_t);
    if (!file.seek(pageTable) || file.read(positions(), bytes) != static_cast<int>(bytes) || !file.seek(visibleTable) ||
        file.read(starts(), bytes) != static_cast<int>(bytes) ||
        !std::all_of(positions(), positions() + count,
                     [&](uint32_t pos) { return pos >= headerSize && pos < pageTable; })) {
      *this = {};
    }
  }

  template <typename Entries>
  void assign(const Entries& entries) {
    if (!allocate(entries.size())) return;
    for (size_t i = 0; i < count; ++i) {
      positions()[i] = entries[i].fileOffset;
      starts()[i] = entries[i].visibleTextOffset;
    }
  }

  bool has(size_t page) const { return page < count; }
  uint32_t position(size_t page) const { return positions()[page]; }
  uint32_t visibleOffset(size_t page) const { return starts()[page]; }
  std::optional<uint16_t> find(uint32_t offset, bool preferFirst, bool partial) const {
    if (!count) return std::nullopt;
    uint16_t page = 0;
    for (size_t i = 0; i < count; ++i) {
      if (starts()[i] > offset) return page;
      page = i;
      if (preferFirst && starts()[i] == offset) return page;
    }
    if (partial && offset > starts()[count - 1]) return std::nullopt;
    return page;
  }
};
