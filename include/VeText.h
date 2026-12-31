#pragma once
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>

// VE.Direct TEXT fields are prefixed by CR LF, not terminated by them.
// Stage values until the raw checksum byte has validated the entire block.
namespace sunrail {
struct VeText {
  enum State { Sync, LF, Label, Value, Check, SkipHex } state=Sync;
  struct Block {
    uint32_t seen=0;
    int32_t raw[17]{};
    uint16_t pid=0, fw=0;
  } block;
  uint8_t sum=0, pos=0;
  char key[16]{}, val[48]{};
  bool invalid=false;
  static int nibble(char c) {
    if(c>='0' && c<='9') return c-'0';
    if(c>='a' && c<='f') return c-'a'+10;
    if(c>='A' && c<='F') return c-'A'+10;
    return -1;
  }
  void field() {
    if(!strcmp(key,"PID") && val[0]=='0' && (val[1]=='x'||val[1]=='X')){
      unsigned id=0;
      for(int i=2;val[i];++i){
        int digit=nibble(val[i]); if(i>=6 || digit<0) return;
        id=id*16+digit;
      }
      block.pid=id; return;
    }
    if(!strcmp(key,"FW") && strlen(val)==3) {
      if(strspn(val,"0123456789")==3)
        block.fw=((val[0]-'0')<<8) | ((val[1]-'0')<<4) | (val[2]-'0');
      return;
    }
    // Same indexes as the HEX register table, only for equivalent quantities.
    static const char* const names[]={"VPV","PPV",nullptr,"V","I","CS","ERR","MPPT",
      nullptr,"OR",nullptr,"H20","H21","H22","H23",nullptr,"H19"};
    for(unsigned i=0;i<17;++i) {
      if(!names[i] || strcmp(names[i],key)) continue;
      char *end=nullptr;
      errno=0;
      const long n=strtol(val,&end,i==9?16:10);
      if(errno || end==val || *end || n>INT32_MAX || n<INT32_MIN || (n<0 && i!=4)) return;
      block.raw[i]=n;
      block.seen|=1u<<i;
      return;
    }
  }
  int feed(uint8_t b) {
    if(state==Check) {
      state=Sync;
      return !invalid && uint8_t(sum+b)==0 ? 1 : -1;
    }
    if(state==SkipHex) { if(b=='\n')state=Sync; return 0; }
    if(b==':') { state=SkipHex; return 0; }
    if(state==Sync) {
      if(b!='\r') return 0;
      block=Block{}; sum=0; invalid=false; state=LF; sum=b; return 0;
    }
    sum+=b;
    if(state==LF) {
      if(b!='\n') {state=Sync; return -1;}
      pos=0; state=Label;
    } else if(state==Label) {
      if(b=='\t') {
        key[pos]=0; pos=0;
        state=!strcmp(key,"Checksum")?Check:Value;
      } else if(b>=32 && b<=126 && pos<sizeof(key)-1) key[pos++]=char(b);
      else {state=Sync; return -1;}
    } else if(b=='\r') {
      val[pos]=0;
      if(!invalid) field();
      state=LF;
    } else if(b>=32 && b<=126 && pos<sizeof(val)-1) val[pos++]=char(b);
    else invalid=true;
    return 0;
  }
};
}
