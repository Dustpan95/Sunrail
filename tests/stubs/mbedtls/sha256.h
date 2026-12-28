#pragma once
// Host adapter for the same digest API used by Firmware.h.
#include <openssl/evp.h>
struct mbedtls_sha256_context {
  EVP_MD_CTX *ctx;
};
inline void mbedtls_sha256_init(mbedtls_sha256_context *s) {
  s->ctx = EVP_MD_CTX_new();
}
inline void mbedtls_sha256_free(mbedtls_sha256_context *s) {
  EVP_MD_CTX_free(s->ctx);
  s->ctx = nullptr;
}
inline int mbedtls_sha256_starts_ret(mbedtls_sha256_context *s, int) {
  return EVP_DigestInit_ex(s->ctx, EVP_sha256(), nullptr) != 1;
}
inline int mbedtls_sha256_update_ret(mbedtls_sha256_context *s,
                                     const unsigned char *b, size_t n) {
  return EVP_DigestUpdate(s->ctx, b, n) != 1;
}
inline int mbedtls_sha256_finish_ret(mbedtls_sha256_context *s,
                                     unsigned char *b) {
  return EVP_DigestFinal_ex(s->ctx, b, nullptr) != 1;
}
