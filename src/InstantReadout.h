#pragma once
#include "Protocol.h"

namespace integrations {
// Victron company ID 02e1, product advertisement 10, solar charger record 01.
// The 12-byte record occupies a single AES-CTR block. This format has no MAC.
// Never feed it into command validation or the wired equipment interlocks.
struct Solar {
  uint64_t at=0;
  uint16_t pid=0,sequence=0,wh10=0,power=0,load=0;
  uint8_t stage=0,error=0;
  int16_t voltage=0,current=0;
  template<class Decrypt>
  bool parse(const uint8_t *p,size_t n,uint64_t now,const uint8_t *key,Decrypt decrypt){
    if(n!=22||p[0]!=0xe1||p[1]!=2||p[2]!=0x10||p[6]!=1||p[9]!=key[0])return false;
    uint16_t seq=wire::le(p+7);
    if(at && seq==sequence && now-at<60000)return false;
    uint8_t nonce[16]={p[7],p[8]},d[12]={};
    if(!decrypt(key,nonce,p+10,d))return false;
    int16_t v=wire::le(d+2),a=wire::le(d+4);
    if(d[0]==255||v<=0||v>8000||a<-200||a>3000)return false;
    at=now;sequence=seq;pid=wire::le(p+4);stage=d[0];error=d[1];voltage=v;current=a;
    wh10=wire::le(d+6);power=wire::le(d+8);load=wire::le(d+10)&511;
    return true;
  }
  void report(JsonObject o,uint64_t now) const {
    bool ok=at && now-at<20000;
    o["ok"]=ok;
    if(!ok)return;
    o["age_ms"]=now-at;o["pid"]=pid;o["stage"]=stage;
    if(error!=255)o["error"]=error;
    o["out_v"]=voltage/100.;o["out_a"]=current/10.;
    if(wh10!=65535)o["today_kwh"]=wh10/100.;
    if(power!=65535)o["pv_w"]=power;
    if(load!=511)o["load_a"]=load/10.;
  }
};
}
