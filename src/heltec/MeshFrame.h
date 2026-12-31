#pragma once
#include "MeshPolicy.h"

namespace air {
// Broadcast only. Standard Meshtastic Data { TEXT_MESSAGE_APP, payload }.
// Use the protocol's 16-byte header and the platform's AES-256-CTR provider.
struct Frame {
  uint8_t bytes[176]={};
  size_t size=0;
  static void le32(uint8_t *out,uint32_t value){
    for(int i=0;i<4;i++)out[i]=uint8_t(value>>(8*i));
  }
  template<typename Encrypt>
  bool encode(const Channel &ch,uint32_t sender,uint32_t packet,const Report &r,Encrypt encrypt){
    size=0;
    size_t n=strnlen(r.text,sizeof r.text);
    if(!ch.valid()||sender<4||sender==UINT32_MAX||!packet||!n||n>=sizeof r.text)return false;
    uint8_t body[148]={8,1,18},iv[16]={};
    size_t prefix=4;
    body[3]=uint8_t(n);
    if(n>=128)body[prefix++]=1;
    memcpy(body+prefix,r.text,n);
    le32(bytes,UINT32_MAX);le32(bytes+4,sender);le32(bytes+8,packet);
    bytes[12]=2|(2<<5);
    uint8_t hint=0;
    for(char c:"Sunrail")hint^=c;
    for(uint8_t x:ch.key)hint^=x;
    bytes[13]=hint;bytes[14]=0;bytes[15]=uint8_t(sender);
    le32(iv,packet);le32(iv+8,sender);
    if(!encrypt(ch.key,iv,body,prefix+n,bytes+16))return false;
    size=16+prefix+n;
    return true;
  }
};
}
