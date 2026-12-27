#include "License.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace libby {

namespace {

constexpr size_t RSA_BLOCK = 128;

bool uuidBytes(const xml::Node& license, const char* element, uint8_t (&out)[16]) {
  const xml::Node* node = xml::find(license, element);
  if (!node) return false;
  std::string text = node->content();
  if (text.rfind("urn:uuid:", 0) == 0) text.erase(0, 9);
  size_t digits = 0;
  for (const char c : text) {
    if (!isxdigit(static_cast<unsigned char>(c))) continue;
    if (digits == 32) break;
    const int value = c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10;
    out[digits / 2] = static_cast<uint8_t>(digits % 2 ? out[digits / 2] | value : value << 4);
    digits++;
  }
  return digits == 32;
}

// The number that starts `keyType`, modulo 16 and never negative; 0 without one.
size_t rotation(const std::string& keyType) {
  size_t at = keyType.find_first_not_of(" \t\r\n");
  if (at == std::string::npos) return 0;
  const bool negative = keyType[at] == '-';
  if (negative || keyType[at] == '+') at++;
  size_t value = 0;
  for (; at < keyType.size() && isdigit(static_cast<unsigned char>(keyType[at])); at++) {
    value = (value * 10 + static_cast<size_t>(keyType[at] - '0')) % 16;
  }
  return negative ? (16 - value) % 16 : value;
}

// Licences with a `keyType` wrap the RSA block in AES. The key is cut from the
// hash of the type, and the IV mixes the three ids of the grant.
bool unwrapTyped(const xml::Node& license, const std::string& keyType, freeink::content::Crypto& crypto, Bytes& block) {
  if (block.empty() || block.size() % 16 != 0) return false;
  uint8_t digest[32];
  crypto.sha256(reinterpret_cast<const uint8_t*>(keyType.data()), keyType.size(), digest);
  const size_t shift = rotation(keyType);
  uint8_t key[16];
  memcpy(key, digest + 2 * shift, 16 - shift);
  memcpy(key + 16 - shift, digest + shift, shift);

  uint8_t iv[16] = {};
  for (const char* element : {"device", "fulfillment", "voucher"}) {
    uint8_t id[16];
    if (!uuidBytes(license, element, id)) return false;
    for (size_t i = 0; i < sizeof(iv); i++) iv[i] ^= id[i];
  }
  if (!crypto.aes128CbcDecrypt(key, iv, block.data(), block.size(), block.data())) return false;
  if (std::all_of(block.end() - 16, block.end(), [](const uint8_t b) { return b == 16; })) {
    block.resize(block.size() - 16);
  }
  return true;
}

}  // namespace

int64_t licenseExpiry(const xml::Node& license) {
  const xml::Node* display = xml::find(license, "display");
  if (!display) return 0;
  int64_t end = 0;
  const xml::Node* until = xml::find(*display, "until");
  if (until && parseTime(until->content(), end)) return end;
  const xml::Node* duration = xml::find(*display, "duration");
  const xml::Node* date = xml::find(license, "date");
  if (duration && date && parseTime(date->content(), end)) {
    const long long seconds = strtoll(duration->content().c_str(), nullptr, 10);
    if (seconds > 0 && seconds < 1000LL * 366 * 86400) return end + seconds;
  }
  return 0;
}

Status contentKey(const xml::Node& license, const std::string& user, const Bytes& licenseKey,
                  freeink::content::Crypto& crypto, uint8_t (&key)[16]) {
  const xml::Node* owner = xml::find(license, "user");
  if (owner && owner->content() != user) return Error::WrongAccount;
  const xml::Node* wrapped = xml::find(license, "encryptedKey");
  if (!wrapped) return Error::License;
  Bytes block = unbase64(wrapped->content());
  const std::string* keyType = wrapped->findAttribute("keyType");
  if (keyType && !keyType->empty() && !unwrapTyped(license, *keyType, crypto, block)) return Error::License;
  if (block.size() != RSA_BLOCK || licenseKey.empty()) return Error::License;

  uint8_t plain[RSA_BLOCK];
  const int32_t size =
      crypto.rsaPrivateRaw(licenseKey.data(), licenseKey.size(), block.data(), block.size(), plain, sizeof(plain));
  // PKCS#1 v1.5: 00 02, padding, 00, then the 16-byte key.
  const bool valid = size == static_cast<int32_t>(RSA_BLOCK) && plain[0] == 0 && plain[1] == 2 &&
                     plain[RSA_BLOCK - sizeof(key) - 1] == 0;
  if (valid) memcpy(key, plain + RSA_BLOCK - sizeof(key), sizeof(key));
  wipe(plain, sizeof(plain));
  return valid ? Status() : Status(Error::License);
}

}  // namespace libby
