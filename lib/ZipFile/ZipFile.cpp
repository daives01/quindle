#include "ZipFile.h"

#include <BufferedFile.h>
#include <HalStorage.h>
#include <InflateStream.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>
#include <new>

struct ZipInflateCtx {
  HalFile* file = nullptr;
  size_t fileRemaining = 0;
  uint8_t* readBuf = nullptr;
  size_t readBufSize = 0;
};

namespace {
constexpr uint16_t ZIP_METHOD_STORED = 0;
constexpr uint16_t ZIP_METHOD_DEFLATED = 8;
// Central directory header excluding the filename, extra field, and comment.
constexpr size_t CENTRAL_HEADER_BYTES = 46;
constexpr uint32_t CENTRAL_HEADER_SIGNATURE = 0x02014b50;

uint16_t readLe16(const uint8_t* bytes) {
  uint16_t value;
  // memcpy to avoid unaligned access issues
  memcpy(&value, bytes, sizeof(value));
  return value;
}

uint32_t readLe32(const uint8_t* bytes) {
  uint32_t value;
  memcpy(&value, bytes, sizeof(value));
  return value;
}

// RAII zip: opens the zip if not already open, closes on destruction only if
// it performed the open.  Removes the wasOpen/close boilerplate from every method.
class ScopedOpenClose final {
 public:
  [[nodiscard]] explicit ScopedOpenClose(ZipFile& zf) : zf(zf), needsClose(!zf.isOpen()) {
    if (needsClose) ok = zf.open();
  }
  ~ScopedOpenClose() {
    if (needsClose && ok) zf.close();
  }
  ScopedOpenClose(const ScopedOpenClose&) = delete;
  ScopedOpenClose& operator=(const ScopedOpenClose&) = delete;
  ScopedOpenClose(ScopedOpenClose&&) = delete;
  ScopedOpenClose& operator=(ScopedOpenClose&&) = delete;
  explicit operator bool() const { return ok || !needsClose; }

 private:
  ZipFile& zf;
  bool needsClose = false;
  bool ok = true;  // true when zip was already open (no open() call needed)
};

size_t zipFillCallback(void* vctx, const uint8_t** data) {
  auto* ctx = static_cast<ZipInflateCtx*>(vctx);
  if (ctx->fileRemaining == 0) return 0;

  const size_t toRead = ctx->fileRemaining < ctx->readBufSize ? ctx->fileRemaining : ctx->readBufSize;
  const int result = ctx->file->read(ctx->readBuf, toRead);
  // HalFile::read() returns a negative int on error. Treat it as end-of-stream
  // rather than letting the negative-to-size_t conversion underflow fileRemaining
  // and report a huge bytesRead, which would have the inflate library read past
  // the end of readBuf.
  if (result < 0) {
    LOG_ERR("ZIP", "Failed to read compressed data: %d", result);
    return 0;
  }
  const size_t bytesRead = static_cast<size_t>(result);
  ctx->fileRemaining -= bytesRead;

  *data = ctx->readBuf;
  return bytesRead;
}
}  // namespace

bool ZipFile::scanDirectory(const DirectoryVisitor& visit, const bool fromCursor) {
  if (directory) {
    for (size_t i = 0; i < directory->count; ++i) {
      const auto& entry = directory->entries[i];
      if (!visit(entry.name, entry.stat, entry.crc)) break;
    }
    return true;
  }
  const ScopedOpenClose zip{*this};
  if (!zip || !loadZipDetails()) return false;

  const size_t start = zipDetails.centralDirOffset;
  const size_t end = zipDetails.centralDirEnd;
  size_t pos = fromCursor && lastCentralDirPosValid && lastCentralDirPos < end ? lastCentralDirPos : start;
  // A typical directory has dozens of short names per block. Reading each field
  // separately otherwise takes the card lock hundreds of times per chapter.
  serialization::BufferedFileReader input(file, std::min<size_t>(end - start, 2048));
  uint8_t header[CENTRAL_HEADER_BYTES];
  char name[256];
  for (unsigned i = 0; i < zipDetails.totalEntries; ++i) {
    if (pos == end && fromCursor) pos = start;
    if (end - pos < sizeof(header) || (input.position() != pos && !input.seek(pos)) ||
        input.read(header, sizeof(header)) != sizeof(header) || readLe32(header) != CENTRAL_HEADER_SIGNATURE) {
      return false;
    }
    const uint16_t length = readLe16(header + 28);
    const size_t fields = length + readLe16(header + 30) + readLe16(header + 32);
    pos += sizeof(header);
    if (fields > end - pos) return false;
    pos += fields;
    if (length >= sizeof(name)) continue;
    if (input.read(name, length) != length) return false;
    name[length] = '\0';
    const FileStatSlim stat{readLe16(header + 10), readLe32(header + 20), readLe32(header + 24), readLe32(header + 42)};
    if (!visit({name, length}, stat, readLe32(header + 16))) {
      if (fromCursor) {
        lastCentralDirPos = pos;
        lastCentralDirPosValid = true;
      }
      break;
    }
  }
  return true;
}

bool ZipFile::loadAllFileStatSlims() {
  if (directory) return true;
  const ScopedOpenClose zip{*this};
  if (!zip || !loadZipDetails()) return false;
  constexpr size_t MAX_DIRECTORY_BYTES = 512 * 1024;
  const size_t count = zipDetails.totalEntries;
  const size_t bytes = zipDetails.centralDirEnd - zipDetails.centralDirOffset;
  if (!count || bytes > MAX_DIRECTORY_BYTES) return false;
  const size_t capacity = bytes - count * CENTRAL_HEADER_BYTES;
  const size_t allocation = count * (sizeof(Directory::Entry) + sizeof(uint16_t)) + capacity;
  if (allocation > MAX_DIRECTORY_BYTES) return false;
  auto index = makeUniqueNoThrow<Directory>();
  if (!index) return false;
  index->data = HalMemory::allocatePsram(allocation);
  if (!index->data) return false;
  index->entries = reinterpret_cast<Directory::Entry*>(index->data.get());
  index->order = reinterpret_cast<uint16_t*>(index->entries + count);
  index->fileSize = file.size();
  index->endOfData = zipDetails.centralDirOffset;
  auto* names = reinterpret_cast<char*>(index->order + count);
  size_t used = 0;
  bool valid = true;
  if (!scanDirectory([&](std::string_view name, const FileStatSlim& stat, uint32_t crc) {
        if (name.size() > capacity - used) {
          valid = false;
          return false;
        }
        memcpy(names + used, name.data(), name.size());
        const size_t i = index->count++;
        index->order[i] = i;
        new (index->entries + i) Directory::Entry{{names + used, name.size()}, stat, crc};
        used += name.size();
        return true;
      }) ||
      !valid)
    return false;
  auto* order = index->order;
  std::sort(order, order + index->count,
            [&](uint16_t a, uint16_t b) { return index->entries[a].name < index->entries[b].name; });
  // Duplicate names depend on the scan cursor. Preserve the original lookup semantics.
  for (size_t i = 1; i < index->count; ++i) {
    if (index->entries[order[i - 1]].name == index->entries[order[i]].name) return false;
  }
  ownedDirectory = std::move(index);
  directory = ownedDirectory.get();
  return true;
}

bool ZipFile::loadFileStatSlim(const char* filename, FileStatSlim* fileStat) {
  if (directory) {
    const std::string_view name(filename);
    auto* end = directory->order + directory->count;
    const auto* match = std::lower_bound(directory->order, end, name, [this](uint16_t i, std::string_view key) {
      return directory->entries[i].name < key;
    });
    if (match == end || directory->entries[*match].name != name) return false;
    *fileStat = directory->entries[*match].stat;
    return true;
  }
  if (lastLookupValid && lastLookupName == filename) {
    *fileStat = lastLookup;
    return true;
  }

  const std::string_view wanted(filename);
  bool found = false;
  auto match = [&](std::string_view name, const FileStatSlim& stat, uint32_t) {
    if (name != wanted) return true;
    *fileStat = stat;
    lastLookupName = name;
    lastLookup = stat;
    lastLookupValid = true;
    found = true;
    return false;
  };
  return scanDirectory(std::ref(match), true) && found;
}

bool ZipFile::seekToData(const FileStatSlim& stat) {
  uint8_t header[30];
  if (!file.seek(stat.localHeaderOffset) || file.read(header, sizeof(header)) != sizeof(header) ||
      readLe32(header) != 0x04034b50 || readLe16(header + 8) != stat.method) {
    LOG_ERR("ZIP", "Invalid local header");
    return false;
  }
  const uint64_t offset =
      uint64_t{stat.localHeaderOffset} + sizeof(header) + readLe16(header + 26) + readLe16(header + 28);
  const uint64_t end = directory ? directory->endOfData : zipDetails.isSet ? zipDetails.centralDirOffset : file.size();
  if (offset + stat.compressedSize > end ||
      (stat.method == ZIP_METHOD_STORED && stat.compressedSize != stat.uncompressedSize))
    return false;
  return file.seek(static_cast<size_t>(offset));
}

bool ZipFile::loadZipDetails() {
  if (zipDetails.isSet) return true;
  constexpr size_t FOOTER = 22;
  const size_t size = file.size();
  if (size < FOOTER) return false;

  const auto parseFooter = [&](const uint8_t* bytes, const size_t offset) {
    if (readLe32(bytes) != 0x06054b50 || readLe16(bytes + 20) != size - offset - FOOTER) return false;
    const uint32_t start = readLe32(bytes + 16);
    const uint32_t length = readLe32(bytes + 12);
    const uint16_t count = readLe16(bytes + 10);
    if (start > offset || length > offset - start || count > length / CENTRAL_HEADER_BYTES) return false;
    zipDetails = {start, start + length, count, true};
    return true;
  };

  // Most EPUBs have no archive comment.
  uint8_t footer[FOOTER];
  if (!file.seek(size - FOOTER) || file.read(footer, FOOTER) != FOOTER) return false;
  if (parseFooter(footer, size - FOOTER)) return true;

  // A ZIP comment can be 65535 bytes. Overlap windows so a footer can straddle them.
  constexpr size_t WINDOW = 1024;
  const auto buffer = makeUniqueNoThrow<uint8_t[]>(WINDOW);
  if (!buffer) return false;
  const size_t first = size - std::min(size, FOOTER + UINT16_MAX);
  size_t end = size;
  while (end - first >= FOOTER) {
    const size_t length = std::min(WINDOW, end - first);
    const size_t start = end - length;
    if (!file.seek(start) || file.read(buffer.get(), length) != static_cast<int>(length)) return false;
    for (int i = static_cast<int>(length - FOOTER); i >= 0; --i) {
      if (buffer[i] == 0x50 && parseFooter(buffer.get() + i, start + i)) return true;
    }
    end = start + FOOTER - 1;
  }
  LOG_ERR("ZIP", "EOCD signature not found in zip file");
  return false;
}

bool ZipFile::open() {
  if (!Storage.openFileForRead("ZIP", filePath, file)) return false;
  if (directory && file.size() != directory->fileSize) directory = nullptr;
  return true;
}

bool ZipFile::close() {
  if (file) {
    // Explicit close() required: member variable persists beyond function scope
    file.close();
  }
  lastCentralDirPos = 0;
  lastCentralDirPosValid = false;
  // The archive may change before the next open.
  zipDetails = {};
  lastLookupValid = false;
  return true;
}

bool ZipFile::getInflatedFileSize(const char* filename, size_t* size) {
  FileStatSlim fileStat = {};
  if (!loadFileStatSlim(filename, &fileStat)) {
    return false;
  }

  *size = static_cast<size_t>(fileStat.uncompressedSize);
  return true;
}

int ZipFile::fillUncompressedSizes(std::deque<SizeTarget>& targets, std::deque<uint32_t>& sizes) {
  if (targets.empty()) return 0;
  int matched = 0;
  auto match = [&](std::string_view name, const FileStatSlim& stat, uint32_t) {
    const SizeTarget key{fnvHash64(name.data(), name.size()), static_cast<uint16_t>(name.size()), 0};
    auto it = std::lower_bound(targets.begin(), targets.end(), key, [](const SizeTarget& a, const SizeTarget& b) {
      return a.hash < b.hash || (a.hash == b.hash && a.len < b.len);
    });
    while (it != targets.end() && it->hash == key.hash && it->len == key.len) {
      if (it->index < sizes.size()) {
        sizes[it->index] = stat.uncompressedSize;
        ++matched;
      }
      ++it;
    }
    return matched < static_cast<int>(targets.size());
  };
  scanDirectory(std::ref(match));
  return matched;
}

uint8_t* ZipFile::readFileToMemory(const char* filename, size_t* size, const bool trailingNullByte) {
  const ScopedOpenClose zip{*this};
  if (!zip) return nullptr;

  FileStatSlim fileStat = {};
  if (!loadFileStatSlim(filename, &fileStat)) return nullptr;

  if (!seekToData(fileStat)) return nullptr;

  const auto deflatedDataSize = fileStat.compressedSize;
  const auto inflatedDataSize = fileStat.uncompressedSize;
  if (trailingNullByte && inflatedDataSize == UINT32_MAX) return nullptr;
  const size_t dataSize = static_cast<size_t>(inflatedDataSize) + trailingNullByte;
  const auto data = static_cast<uint8_t*>(malloc(dataSize));
  if (data == nullptr) {
    LOG_ERR("ZIP", "Failed to allocate memory for output buffer (%zu bytes)", dataSize);
    return nullptr;
  }

  if (fileStat.method == ZIP_METHOD_STORED) {
    // no deflation, just read content
    const size_t dataRead = file.read(data, inflatedDataSize);

    if (dataRead != inflatedDataSize) {
      LOG_ERR("ZIP", "Failed to read data");
      free(data);
      return nullptr;
    }

    // Continue out of block with data set
  } else if (fileStat.method == ZIP_METHOD_DEFLATED) {
    const size_t readBufferSize = std::clamp<size_t>(deflatedDataSize, 1, 8192);
    auto* fileReadBuffer = static_cast<uint8_t*>(malloc(readBufferSize));
    if (!fileReadBuffer) {
      LOG_ERR("ZIP", "Failed to allocate memory for zip file read buffer");
      free(data);
      return nullptr;
    }

    ZipInflateCtx ctx;
    ctx.file = &file;
    ctx.fileRemaining = deflatedDataSize;
    ctx.readBuf = fileReadBuffer;
    ctx.readBufSize = readBufferSize;

    // One-shot mode: `data` holds the entire output, so back-references
    // resolve inside it and no 32KB window is allocated.
    InflateStream inflate;
    if (!inflate.init(false)) {
      LOG_ERR("ZIP", "Failed to init inflate stream for %s", filename);
      free(fileReadBuffer);
      free(data);
      return nullptr;
    }
    inflate.setFill(zipFillCallback, &ctx);

    if (!inflate.read(data, inflatedDataSize)) {
      LOG_ERR("ZIP", "Failed to inflate file");
      free(fileReadBuffer);
      free(data);
      return nullptr;
    }
    free(fileReadBuffer);

    // Continue out of block with data set
  } else {
    LOG_ERR("ZIP", "Unsupported compression method");
    free(data);
    return nullptr;
  }

  if (trailingNullByte) data[inflatedDataSize] = '\0';
  if (size) *size = inflatedDataSize;
  return data;
}

bool ZipFile::readFileToStream(const char* filename, Print& out, const size_t chunkSize, const bool allowEarlyStop) {
  const ScopedOpenClose zip{*this};
  if (!zip) return false;

  FileStatSlim fileStat = {};
  if (!loadFileStatSlim(filename, &fileStat)) return false;

  if (chunkSize == 0 || !seekToData(fileStat)) return false;
  const auto deflatedDataSize = fileStat.compressedSize;
  const auto inflatedDataSize = fileStat.uncompressedSize;

  if (fileStat.method == ZIP_METHOD_STORED) {
    // no deflation, just read content
    const auto buffer = static_cast<uint8_t*>(malloc(chunkSize));
    if (!buffer) {
      LOG_ERR("ZIP", "Failed to allocate memory for buffer");
      return false;
    }

    size_t remaining = inflatedDataSize;
    while (remaining > 0) {
      const int readResult = file.read(buffer, remaining < chunkSize ? remaining : chunkSize);
      if (readResult <= 0) {  // read() returns -1 on an SD error
        LOG_ERR("ZIP", "Could not read more bytes");
        free(buffer);
        return false;
      }
      const auto dataRead = static_cast<size_t>(readResult);

      if (out.write(buffer, dataRead) != dataRead) {
        free(buffer);
        if (allowEarlyStop) return true;  // sink has what it needs
        LOG_ERR("ZIP", "Failed to write all output bytes to stream");
        return false;
      }
      remaining -= dataRead;
    }

    free(buffer);
    return true;
  }

  if (fileStat.method == ZIP_METHOD_DEFLATED) {
    auto* fileReadBuffer = static_cast<uint8_t*>(malloc(chunkSize));
    if (!fileReadBuffer) {
      LOG_ERR("ZIP", "Failed to allocate memory for zip file read buffer");
      return false;
    }

    auto* outputBuffer = static_cast<uint8_t*>(malloc(chunkSize));
    if (!outputBuffer) {
      LOG_ERR("ZIP", "Failed to allocate memory for output buffer");
      free(fileReadBuffer);
      return false;
    }

    ZipInflateCtx ctx;
    ctx.file = &file;
    ctx.fileRemaining = deflatedDataSize;
    ctx.readBuf = fileReadBuffer;
    ctx.readBufSize = chunkSize;

    InflateStream inflate;
    if (!inflate.init(true)) {
      LOG_ERR("ZIP", "Failed to init inflate stream for %s", filename);
      free(outputBuffer);
      free(fileReadBuffer);
      return false;
    }
    inflate.setFill(zipFillCallback, &ctx);

    bool success = false;
    size_t totalProduced = 0;

    while (true) {
      size_t produced;
      const InflateStream::Status status = inflate.readAtMost(outputBuffer, chunkSize, &produced);

      totalProduced += produced;
      if (totalProduced > static_cast<size_t>(inflatedDataSize)) {
        LOG_ERR("ZIP", "Decompressed size exceeds expected (%zu > %zu)", totalProduced,
                static_cast<size_t>(inflatedDataSize));
        break;
      }

      if (produced > 0) {
        if (out.write(outputBuffer, produced) != produced) {
          if (allowEarlyStop) {
            success = true;  // sink has what it needs
          } else {
            LOG_ERR("ZIP", "Failed to write all output bytes to stream");
          }
          break;
        }
      }

      if (status == InflateStream::Status::Done) {
        if (totalProduced != static_cast<size_t>(inflatedDataSize)) {
          LOG_ERR("ZIP", "Decompressed size mismatch (expected %zu, got %zu)", static_cast<size_t>(inflatedDataSize),
                  totalProduced);
          break;
        }
        LOG_DBG("ZIP", "Decompressed %d bytes into %d bytes", deflatedDataSize, inflatedDataSize);
        success = true;
        break;
      }

      if (status == InflateStream::Status::Error) {
        LOG_ERR("ZIP", "Decompression failed");
        break;
      }
      // InflateStream::Status::Ok: output buffer full, continue
    }

    free(outputBuffer);
    free(fileReadBuffer);
    return success;  // inflate destructor frees the decompressor state + window
  }

  LOG_ERR("ZIP", "Unsupported compression method");
  return false;
}
