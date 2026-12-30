#pragma once
#include <stdint.h>

namespace heltec {
// Keep both bit 7 pins out of the input map. One independent timer per
// contact. Long polling gaps must not be credited as stable debounce time.
struct Contacts {
  uint64_t changed[8]{},at=0;
  uint8_t candidate=0,settled=0,known=0;
  bool valid(uint64_t t)const{return known==255 && t-at<=250;}
  void lost(){known=0;at=0;}
  void sample(uint8_t a,uint8_t b,uint64_t t){
    uint8_t value=uint8_t(~((a&15)|((b&15)<<4)));
    if(!at || t-at>250){
      known=0;candidate=value;
      for(auto &time:changed)time=t;
    }
    for(int i=0;i<8;++i){
      const uint8_t bit=1u<<i;
      if((candidate^value)&bit)changed[i]=t;
      else if(t-changed[i]>=50){
        known|=bit;
        settled=(settled & ~bit)|(value & bit);
      }
    }
    candidate=value;
    at=t;
  }
  void report(JsonObject o,uint64_t now)const{
    bool good=valid(now);
    o["ok"]=good;
    if(good)o["mask"]=settled;else o["mask"]=nullptr;
    auto channels=o.createNestedArray("di");
    for(int i=0;i<8;++i){
      if(good)channels.add(bool(settled&(1u<<i)));
      else channels.add(nullptr);
    }
  }
};
// For a dedicated MCP23017 at 0x20, with power-on defaults and external
// pull-ups. Set only the register pointer, never write a register value.
template<class I2C> bool readPair(I2C &port,uint8_t reg,uint8_t &a,uint8_t &b){
  port.beginTransmission(0x20);
  if(port.write(reg)!=1 || port.endTransmission(false)!=0)return false;
  if(port.requestFrom(uint8_t(0x20),uint8_t(2))!=2)return false;
  int first=port.read(),second=port.read();
  if(first<0 || second<0)return false;
  a=first;b=second;
  return true;
}
template<class I2C> void pollContacts(I2C &port,Contacts &inputs,uint64_t t){
  uint8_t a,b;
  if(!readPair(port,0x0a,a,b) || a || b || // default IOCON incl sequential mode
     !readPair(port,0,a,b) || (a&15)!=15 || (b&15)!=15 || // IODIR
     !readPair(port,2,a,b) || ((a|b)&15) || // no hardware inversion
     !readPair(port,0x12,a,b)){
    inputs.lost();return;
  }
  inputs.sample(a,b,t);
}
} // namespace heltec
