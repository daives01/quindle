#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace libby {

using Bytes = std::vector<uint8_t>;

std::string base64(const uint8_t* data, size_t size);
inline std::string base64(const Bytes& data) { return base64(data.data(), data.size()); }
// Empty when `text` is not base64.
Bytes unbase64(const std::string& text);
std::string hex(const uint8_t* data, size_t size);
std::string percentEncode(const std::string& text);

// "2026-12-26", "2026-12-26T10:00:00Z", with fractions or an offset. False if malformed.
bool parseTime(const std::string& text, int64_t& epoch);
// "2026-12-26T10:00:00Z"
std::string formatTime(int64_t epoch);

// Clears key material in a way the compiler keeps.
void wipe(void* data, size_t size);

}  // namespace libby
