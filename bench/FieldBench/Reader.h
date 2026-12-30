#pragma once
#include "Registers.h"

// Polling only. Nothing received from USB or a radio can become a request.
struct BenchReader {
  wire::Hex ve;
  wire::Jbd jbd;
  wire::Pack pack;
  static constexpr unsigned fields=5;
  double value[fields]{};
  uint32_t stamp[fields]{}, lastBasic=0, lastVE=0, lastBms=0;
  bool valid[fields]{}, basic=false, waiting=false, asked=false;
  unsigned pos=fields-1;
  static unsigned regIndex(unsigned i) {
    constexpr unsigned indexes[]={0,1,8,18,6}; // PV V, W, charger C, sensed battery C, error
    return indexes[i];
  }
  bool live(unsigned i,uint32_t t) const {return valid[i] && t-stamp[i]<4000;}
  bool battery(uint32_t t) const {return basic && t-lastBasic<6000;}
  template<class Solar,class Bms>
  void tick(Solar &s,Bms &b,uint32_t now) {
    // Expired samples remain invalid even after millis wraps again.
    for(unsigned i=0;i<fields;i++)valid[i]=live(i,now);
    basic=battery(now);
    for(unsigned n=0;n<256 && s.available();++n){
      if(ve.feed(s.read())!=1 || !waiting || ve.n<5)continue;
      const auto &r=regs[regIndex(pos)];
      if(ve.bytes[0]!=7 || wire::le(ve.bytes+1)!=r.id)continue;
      waiting=false;
      valid[pos]=!ve.bytes[3] && decodeReg(r,ve.bytes+4,ve.n-5,value[pos]);
      stamp[pos]=now;
    }
    for(unsigned n=0;n<256 && b.available();++n){
      if(jbd.feed(b.read())!=1 || !asked || jbd.bytes[1]!=3)continue;
      asked=false;
      basic=!jbd.bytes[2] && pack.parse(3,jbd.bytes+4,jbd.bytes[3]) &&
            pack.series==4 && pack.v>0 && pack.fets<=3;
      lastBasic=now;
    }
    if(now-lastVE>=300){
      lastVE=now;
      pos=(pos+1)%fields;
      char request[12];
      wire::get(request,regs[regIndex(pos)].id);
      s.print(request);
      waiting=true;
    }
    if(now-lastBms>=1000){
      lastBms=now;
      static const uint8_t request[]={0xdd,0xa5,3,0,0xff,0xfd,0x77};
      b.write(request,sizeof request);
      asked=true;
    }
  }
};
