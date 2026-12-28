#pragma once
#include <openssl/hmac.h>
#define MBEDTLS_MD_SHA256 1
inline const EVP_MD *mbedtls_md_info_from_type(int) { return EVP_sha256(); }
inline int mbedtls_md_hmac(const EVP_MD *md, const unsigned char *k, size_t len,
                           const unsigned char *msg, size_t n, unsigned char *out) {
  return HMAC(md,k,len,msg,n,out,nullptr) ? 0 : -1;
}
