#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

class HalFile {
 public:
  explicit operator bool() const { return open_; }
  bool close() {
    EXPECT_TRUE(initialized_) << "Closing a default HalFile asserts on device";
    open_ = false;
    return true;
  }
  bool seek(size_t position) {
    position_ = position;
    return true;
  }
  size_t position() const { return position_; }
  size_t size() const { return data_.size(); }
  size_t write(const void* src, size_t len) {
    if (failWrite) return 0;
    data_.append(static_cast<const char*>(src), len);
    position_ += len;
    return len;
  }
  int read(void* dst, size_t len) {
    if (position_ >= size()) return 0;
    len = std::min(len, size() - position_);
    memcpy(dst, data_.data() + position_, len);
    position_ += len;
    return static_cast<int>(len);
  }
  bool failWrite = false;
  void markOpen() {
    position_ = 0;
    initialized_ = true;
    open_ = true;
  }

 private:
  std::string data_;
  bool open_ = false;
  bool initialized_ = false;
  size_t position_ = 0;
};

struct TestStorage {
  bool failWrite = false;
  int writeOpens = 0;
  int readOpens = 0;

  bool openFileForWrite(const char*, const std::string&, HalFile& file) {
    writeOpens++;
    file.failWrite = failWrite;
    file.markOpen();
    return true;
  }
  bool openFileForRead(const char*, const std::string&, HalFile& file) {
    readOpens++;
    file.markOpen();
    return true;
  }
  bool exists(const char*) const { return false; }
  bool remove(const char*) { return true; }
};

inline TestStorage Storage;
