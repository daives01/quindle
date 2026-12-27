#include "Codec.h"

#include <Util.h>

#include <cctype>
#include <cstdio>

namespace libby {

namespace {

// Days between 1970-01-01 and a Gregorian date.
int64_t daysFromCivil(int64_t year, const int month, const int day) {
  if (month <= 2) year--;
  const int64_t era = year / 400;
  const int64_t yearOfEra = year - era * 400;
  const int64_t dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  return era * 146097 + yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear - 719468;
}

struct Reader {
  const std::string& text;
  size_t at = 0;

  bool number(const size_t digits, int& out) {
    out = 0;
    for (size_t i = 0; i < digits; i++, at++) {
      if (at >= text.size() || !isdigit(static_cast<unsigned char>(text[at]))) return false;
      out = out * 10 + (text[at] - '0');
    }
    return true;
  }
  bool skip(const char c) {
    if (at >= text.size() || text[at] != c) return false;
    at++;
    return true;
  }
};

}  // namespace

std::string base64(const uint8_t* data, const size_t size) {
  static constexpr char ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((size + 2) / 3 * 4);
  for (size_t i = 0; i < size; i += 3) {
    const size_t left = size - i;
    const uint32_t group =
        static_cast<uint32_t>(data[i]) << 16 | (left > 1 ? data[i + 1] << 8 : 0) | (left > 2 ? data[i + 2] : 0);
    out += ALPHABET[group >> 18];
    out += ALPHABET[group >> 12 & 63];
    out += left > 1 ? ALPHABET[group >> 6 & 63] : '=';
    out += left > 2 ? ALPHABET[group & 63] : '=';
  }
  return out;
}

Bytes unbase64(const std::string& text) {
  Bytes out(text.size() / 4 * 3 + 3);
  const int32_t size = freeink::content::base64Decode(text.data(), text.size(), out.data(), out.size());
  out.resize(size > 0 ? static_cast<size_t>(size) : 0);
  return out;
}

std::string hex(const uint8_t* data, const size_t size) {
  static constexpr char DIGITS[] = "0123456789abcdef";
  std::string out;
  out.reserve(size * 2);
  for (size_t i = 0; i < size; i++) {
    out += DIGITS[data[i] >> 4];
    out += DIGITS[data[i] & 15];
  }
  return out;
}

std::string percentEncode(const std::string& text) {
  static constexpr char DIGITS[] = "0123456789ABCDEF";
  std::string out;
  for (const unsigned char c : text) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += static_cast<char>(c);
    } else {
      out += '%';
      out += DIGITS[c >> 4];
      out += DIGITS[c & 15];
    }
  }
  return out;
}

bool parseTime(const std::string& text, int64_t& epoch) {
  Reader in{text};
  int year, month, day;
  if (!in.number(4, year) || !in.skip('-') || !in.number(2, month) || !in.skip('-') || !in.number(2, day)) return false;
  if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31) return false;
  epoch = daysFromCivil(year, month, day) * 86400;
  if (in.at == text.size()) return true;

  int hour, minute, second = 0;
  if (!in.skip('T') && !in.skip(' ')) return false;
  if (!in.number(2, hour) || !in.skip(':') || !in.number(2, minute)) return false;
  if (in.skip(':') && !in.number(2, second)) return false;
  if (hour > 24 || minute > 59 || second > 60) return false;
  if (in.skip('.')) {
    while (in.at < text.size() && isdigit(static_cast<unsigned char>(text[in.at]))) in.at++;
  }
  epoch += hour * 3600 + minute * 60 + second;
  if (in.at == text.size()) return true;
  if (in.skip('Z')) return in.at == text.size();
  const bool ahead = in.skip('+');
  if (!ahead && !in.skip('-')) return false;
  int offsetHour, offsetMinute = 0;
  if (!in.number(2, offsetHour)) return false;
  in.skip(':');
  if (in.at < text.size() && !in.number(2, offsetMinute)) return false;
  const int64_t offset = offsetHour * 3600 + offsetMinute * 60;
  epoch += ahead ? -offset : offset;
  return in.at == text.size();
}

std::string formatTime(const int64_t epoch) {
  int64_t days = epoch / 86400;
  const int seconds = static_cast<int>(epoch % 86400);
  int year = 1970;
  const auto yearDays = [](const int y) { return (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) ? 366 : 365; };
  while (days >= yearDays(year)) days -= yearDays(year++);
  int month = 1;
  while (month < 12 && daysFromCivil(year, month + 1, 1) - daysFromCivil(year, 1, 1) <= days) month++;
  const int day = static_cast<int>(days - (daysFromCivil(year, month, 1) - daysFromCivil(year, 1, 1))) + 1;
  char out[40];
  snprintf(out, sizeof(out), "%04d-%02d-%02dT%02d:%02d:%02dZ", year, month, day, seconds / 3600, seconds / 60 % 60,
           seconds % 60);
  return out;
}

void wipe(void* data, size_t size) {
  volatile auto* bytes = static_cast<volatile uint8_t*>(data);
  while (size--) *bytes++ = 0;
}

}  // namespace libby
