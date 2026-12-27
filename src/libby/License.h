#pragma once

#include <string>

#include "Codec.h"
#include "Platform.h"
#include "Xml.h"

// From an ADEPT licence to the key of one book.
namespace libby {

inline constexpr char ADEPT_NS[] = "http://ns.adobe.com/adept";

// When the loan ends in epoch seconds, or 0 when the licence names no end.
int64_t licenseExpiry(const xml::Node& license);

// `licenseKey` is the account's PKCS#8 private key. The caller wipes `key`.
Status contentKey(const xml::Node& license, const std::string& user, const Bytes& licenseKey,
                  freeink::content::Crypto& crypto, uint8_t (&key)[16]);

}  // namespace libby
