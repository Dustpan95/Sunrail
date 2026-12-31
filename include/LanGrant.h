#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace sunrail {
// One authorization per LAN upload. Never returned by diagnostics or persisted.
struct LanGrant {
  char key[33]{};
  uint8_t digest[32]{};
  uint32_t peer=0, bytes=0;
  uint64_t issued=0;
  bool valid=false;

  static bool neighbor(uint32_t local, uint32_t remote, uint32_t mask) {
    return local && remote && mask && local!=remote && ((local^remote)&mask)==0;
  }
  static int hexDigit(char c) {
    return c>='0'&&c<='9' ? c-'0' : c>='a'&&c<='f' ? c-'a'+10 : -1;
  }
  bool issue(uint32_t address, uint32_t length, const char *hash,
             const uint8_t *nonce, uint64_t now) {
    valid=false;
    if(!address || !hash || strlen(hash)!=64 || !nonce) return false;
    for(int i=0;i<32;++i){
      int a=hexDigit(hash[2*i]), b=hexDigit(hash[2*i+1]);
      if(a<0 || b<0) return false;
      digest[i]=uint8_t(16*a+b);
    }
    const char *digits="0123456789abcdef";
    for(int i=0;i<16;++i){
      key[2*i]=digits[nonce[i]>>4];
      key[2*i+1]=digits[nonce[i]&15];
    }
    peer=address;bytes=length;issued=now;valid=true;
    return true;
  }
  bool take(uint32_t address, size_t length, const char *token, uint64_t now) {
    if(!valid || address!=peer || length!=bytes || now-issued>=30000 ||
       !token || strlen(token)!=32 || memcmp(key,token,32)) return false;
    valid=false;
    return true;
  }
};
}
