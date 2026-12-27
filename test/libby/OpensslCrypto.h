#pragma once

#include <Crypto.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/pkcs12.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

#include <cstring>
#include <memory>

// The SDK's crypto interface on OpenSSL, for the computer.
class OpensslCrypto : public freeink::content::Crypto {
  using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;

  static Key privateKey(const uint8_t* der, const size_t size) {
    const uint8_t* at = der;
    return Key(d2i_AutoPrivateKey(nullptr, &at, static_cast<long>(size)), EVP_PKEY_free);
  }

  // Unpadded m^d mod n.
  static int32_t privateOperation(const uint8_t* der, const size_t derSize, const uint8_t* in, const size_t size,
                                  uint8_t* out, size_t capacity) {
    const Key key = privateKey(der, derSize);
    if (!key) return -1;
    const std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> context(EVP_PKEY_CTX_new(key.get(), nullptr),
                                                                              EVP_PKEY_CTX_free);
    if (EVP_PKEY_decrypt_init(context.get()) != 1 || EVP_PKEY_CTX_set_rsa_padding(context.get(), RSA_NO_PADDING) != 1 ||
        EVP_PKEY_decrypt(context.get(), out, &capacity, in, size) != 1) {
      return -1;
    }
    return static_cast<int32_t>(capacity);
  }

  static bool cbc(const uint8_t* key, const uint8_t* iv, const uint8_t* in, const size_t size, uint8_t* out,
                  const bool encrypt) {
    const std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> context(EVP_CIPHER_CTX_new(),
                                                                                  EVP_CIPHER_CTX_free);
    int length = 0, last = 0;
    if (EVP_CipherInit_ex(context.get(), EVP_aes_128_cbc(), nullptr, key, iv, encrypt) != 1) return false;
    EVP_CIPHER_CTX_set_padding(context.get(), encrypt);
    return EVP_CipherUpdate(context.get(), out, &length, in, static_cast<int>(size)) == 1 &&
           EVP_CipherFinal_ex(context.get(), out + length, &last) == 1;
  }

 public:
  int32_t rsaPrivateRaw(const uint8_t* pkcs8, size_t pkcs8Size, const uint8_t* in, size_t size, uint8_t* out,
                        size_t capacity) override {
    return privateOperation(pkcs8, pkcs8Size, in, size, out, capacity);
  }
  bool aes128CbcDecrypt(const uint8_t key[16], const uint8_t iv[16], const uint8_t* in, size_t size,
                        uint8_t* out) override {
    return size % 16 == 0 && cbc(key, iv, in, size, out, false);
  }
  bool aes128CbcEncrypt(const uint8_t key[16], const uint8_t iv[16], const uint8_t* in, size_t size,
                        uint8_t* out) override {
    return cbc(key, iv, in, size, out, true);
  }
  void sha1(const uint8_t* data, size_t size, uint8_t out[20]) override {
    EVP_Digest(data, size, out, nullptr, EVP_sha1(), nullptr);
  }
  void sha256(const uint8_t* data, size_t size, uint8_t out[32]) override {
    EVP_Digest(data, size, out, nullptr, EVP_sha256(), nullptr);
  }
  bool rsaGenerate(freeink::content::RsaKeyPairDer* out) override {
    const Key key(EVP_RSA_gen(1024), EVP_PKEY_free);
    if (!key) return false;
    out->spki.resize(static_cast<size_t>(i2d_PUBKEY(key.get(), nullptr)));
    uint8_t* at = out->spki.data();
    i2d_PUBKEY(key.get(), &at);
    return pkcs8(key.get(), out->pkcs8);
  }
  bool rsaPublicEncrypt(const uint8_t* certificate, size_t certificateSize, const uint8_t* in, size_t size,
                        uint8_t* out, size_t capacity, size_t* outSize) override {
    const uint8_t* at = certificate;
    const std::unique_ptr<X509, decltype(&X509_free)> x509(d2i_X509(nullptr, &at, static_cast<long>(certificateSize)),
                                                           X509_free);
    if (!x509) return false;
    const std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> context(
        EVP_PKEY_CTX_new(X509_get0_pubkey(x509.get()), nullptr), EVP_PKEY_CTX_free);
    *outSize = capacity;
    return EVP_PKEY_encrypt_init(context.get()) == 1 &&
           EVP_PKEY_CTX_set_rsa_padding(context.get(), RSA_PKCS1_PADDING) == 1 &&
           EVP_PKEY_encrypt(context.get(), out, outSize, in, size) == 1;
  }
  bool rsaPrivateSignRaw(const uint8_t* pkcs8, size_t pkcs8Size, const uint8_t hash[20], uint8_t out[128]) override {
    uint8_t block[128];
    memset(block, 0xFF, sizeof(block));
    block[0] = 0;
    block[1] = 1;
    block[128 - 21] = 0;
    memcpy(block + 128 - 20, hash, 20);
    return privateOperation(pkcs8, pkcs8Size, block, sizeof(block), out, 128) == 128;
  }
  bool pkcs12Extract(const uint8_t* data, size_t size, const std::string& password, std::vector<uint8_t>* keyPkcs8,
                     std::vector<uint8_t>* certificate) override {
    const uint8_t* at = data;
    const std::unique_ptr<PKCS12, decltype(&PKCS12_free)> bundle(d2i_PKCS12(nullptr, &at, static_cast<long>(size)),
                                                                 PKCS12_free);
    EVP_PKEY* rawKey = nullptr;
    X509* rawCertificate = nullptr;
    if (!bundle || PKCS12_parse(bundle.get(), password.c_str(), &rawKey, &rawCertificate, nullptr) != 1) return false;
    const Key key(rawKey, EVP_PKEY_free);
    const std::unique_ptr<X509, decltype(&X509_free)> x509(rawCertificate, X509_free);
    if (!key || !x509) return false;
    certificate->resize(static_cast<size_t>(i2d_X509(x509.get(), nullptr)));
    uint8_t* to = certificate->data();
    i2d_X509(x509.get(), &to);
    return pkcs8(key.get(), *keyPkcs8);
  }
  void randomBytes(uint8_t* out, size_t size) override { RAND_bytes(out, static_cast<int>(size)); }

  static bool pkcs8(const EVP_PKEY* key, std::vector<uint8_t>& out) {
    PKCS8_PRIV_KEY_INFO* info = EVP_PKEY2PKCS8(key);
    if (!info) return false;
    out.resize(static_cast<size_t>(i2d_PKCS8_PRIV_KEY_INFO(info, nullptr)));
    uint8_t* at = out.data();
    i2d_PKCS8_PRIV_KEY_INFO(info, &at);
    PKCS8_PRIV_KEY_INFO_free(info);
    return true;
  }
};
