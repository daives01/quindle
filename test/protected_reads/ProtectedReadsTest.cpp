#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "ProtectedItem.h"
#include "ReadAheadSource.h"

namespace {
std::vector<uint8_t> pattern(const size_t size) {
  std::vector<uint8_t> bytes(size);
  for (size_t i = 0; i < size; ++i) bytes[i] = static_cast<uint8_t>(i * 31 + i / 251);
  return bytes;
}

class Decryptor final : public freeink::content::ContentDecryptor {
 public:
  std::vector<uint8_t> plain;
  size_t statedSize = 0;
  bool intact = true;
  int reads = 0;

  bool isEncrypted(const std::string&) const override { return true; }
  size_t decryptedSize(const std::string&) const override { return statedSize; }
  bool decryptToSink(const std::string&, freeink::content::ContentChunkSink sink, void* context) override {
    ++reads;
    for (size_t at = 0; at < plain.size(); at += 4096) {
      if (!sink(context, plain.data() + at, std::min<size_t>(4096, plain.size() - at))) return false;
    }
    return intact;
  }
};

using Bytes = std::unique_ptr<uint8_t, decltype(&free)>;

class Source final : public freeink::content::ByteSource {
 public:
  std::vector<uint8_t> bytes = pattern(100000);
  int reads = 0;
  bool broken = false;

  int32_t readAt(uint64_t offset, void* dst, uint32_t len) override {
    ++reads;
    if (broken) return -1;
    if (offset >= bytes.size()) return 0;
    const auto count = std::min<size_t>(len, bytes.size() - offset);
    memcpy(dst, bytes.data() + offset, count);
    return static_cast<int32_t>(count);
  }
  uint64_t size() const override { return bytes.size(); }
};
}  // namespace

// The sizes of a Libby cover that was read three times over.
TEST(ProtectedItemTest, ReadsAnImageLargerThanItsStatedSizeOnce) {
  Decryptor decryptor;
  decryptor.plain = pattern(1445514);
  decryptor.statedSize = 1422576;
  size_t size = 0;
  const Bytes data(readProtectedItem(decryptor, "cover.jpg", &size), &free);
  ASSERT_TRUE(data);
  EXPECT_EQ(std::vector<uint8_t>(data.get(), data.get() + size), decryptor.plain);
  EXPECT_EQ(data.get()[size], 0);
  EXPECT_EQ(decryptor.reads, 1);
}

TEST(ProtectedItemTest, RefusesDamagedAndOversizedItems) {
  Decryptor decryptor;
  decryptor.plain = pattern(100000);
  decryptor.statedSize = 100000;
  decryptor.intact = false;
  EXPECT_EQ(readProtectedItem(decryptor, "a", nullptr), nullptr);
  decryptor.intact = true;
  decryptor.statedSize = 1000;
  EXPECT_EQ(readProtectedItem(decryptor, "a", nullptr), nullptr);
  decryptor.statedSize = SIZE_MAX;
  EXPECT_EQ(readProtectedItem(decryptor, "a", nullptr), nullptr);
}

TEST(ProtectedItemTest, StopsWhenCancelled) {
  Decryptor decryptor;
  decryptor.plain = pattern(100000);
  decryptor.statedSize = 100000;
  std::atomic<bool> cancelled{false};
  EXPECT_TRUE(Bytes(readProtectedItem(decryptor, "a", nullptr, &cancelled), &free));
  cancelled = true;
  EXPECT_EQ(readProtectedItem(decryptor, "a", nullptr, &cancelled), nullptr);
}

TEST(ReadAheadSourceTest, GivesTheSameBytesInFewerReads) {
  Source source;
  std::vector<uint8_t> buffer(ReadAheadSource::CAPACITY);
  ReadAheadSource ahead(source, buffer.data());
  std::vector<uint8_t> got;
  for (uint64_t at = 77; at < source.bytes.size();) {
    uint8_t chunk[2048];
    const auto want = std::min<uint64_t>(sizeof(chunk), source.bytes.size() - at);
    ASSERT_EQ(ahead.readAt(at, chunk, want), static_cast<int32_t>(want));
    got.insert(got.end(), chunk, chunk + want);
    at += want;
  }
  EXPECT_EQ(got, std::vector<uint8_t>(source.bytes.begin() + 77, source.bytes.end()));
  EXPECT_LE(source.reads, 8);
}

TEST(ReadAheadSourceTest, FollowsJumpsAndStopsAtTheEnd) {
  Source source;
  std::vector<uint8_t> buffer(ReadAheadSource::CAPACITY);
  ReadAheadSource ahead(source, buffer.data());
  std::vector<uint8_t> chunk(40000);
  for (const uint64_t at : {99990u, 3u, 60001u, 60000u, 16383u, 99999u, 100000u, 200000u}) {
    for (const uint32_t len : {1u, 46u, 2048u, 16384u, 40000u}) {
      const auto left = at < source.bytes.size() ? source.bytes.size() - at : 0;
      const auto want = std::min<uint64_t>(len, left);
      ASSERT_EQ(ahead.readAt(at, chunk.data(), len), static_cast<int32_t>(want)) << at << " " << len;
      ASSERT_EQ(memcmp(chunk.data(), source.bytes.data() + at * (want > 0), want), 0) << at << " " << len;
    }
  }
}

TEST(ReadAheadSourceTest, ReportsErrorsAndRecovers) {
  Source source;
  std::vector<uint8_t> buffer(ReadAheadSource::CAPACITY);
  ReadAheadSource ahead(source, buffer.data());
  uint8_t byte = 0;
  ASSERT_EQ(ahead.readAt(50000, &byte, 1), 1);
  source.broken = true;
  EXPECT_LT(ahead.readAt(10, &byte, 1), 0);
  source.broken = false;
  EXPECT_EQ(ahead.readAt(50000, &byte, 1), 1);
  EXPECT_EQ(byte, source.bytes[50000]);
}

TEST(ReadAheadSourceTest, WorksWithoutABuffer) {
  Source source;
  ReadAheadSource ahead(source, nullptr);
  uint8_t byte = 0;
  EXPECT_EQ(ahead.readAt(50000, &byte, 1), 1);
  EXPECT_EQ(byte, source.bytes[50000]);
}
