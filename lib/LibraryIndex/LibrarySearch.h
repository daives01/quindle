#pragma once

#include <bitset>

#include "LibraryIndexFile.h"
#include "LibraryText.h"

namespace library {
class LibrarySearch {
  std::bitset<CLIX_MAX_RECORDS> matchingOrdinals;

 public:
  void scan(LibraryIndexFile& index, std::string_view query) {
    matchingOrdinals.reset();
    const std::string needle = fold(query);
    const bool anySeries = index.header().seriesCount > 0;
    std::string author, series;
    for (uint16_t ordinal = 0; ordinal < index.bookCount(); ++ordinal) {
      ClixRecord record{};
      if (!index.readRecord(ordinal, record)) continue;
      matchingOrdinals[ordinal] =
          matchesQuery(std::string_view(record.fold, record.foldLen), needle) ||
          (index.readAuthor(record, author) && matchesQuery(fold(author), needle)) ||
          (anySeries && index.readSeriesName(record, series) && matchesQuery(fold(series), needle));
    }
  }

  uint16_t project(LibraryIndexFile& index, SortOrder sortOrder, uint16_t* rows) const {
    const auto total = index.rowCount(sortOrder);
    uint16_t matchCount = 0;
    for (uint16_t row = 0; row < total; ++row) {
      const auto ordinal = index.ordinalForRow(sortOrder, row);
      if (ordinal < index.bookCount() && matchingOrdinals[ordinal]) rows[matchCount++] = row;
    }
    return matchCount;
  }
};
}  // namespace library
