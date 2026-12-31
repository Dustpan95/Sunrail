#pragma once
#include "Protocol.h"

// The only outbound requests supported by this BLE client are basic
// status and cell voltages. Responses can span several GATT notifications.
namespace heltec {
struct Read {
  uint8_t bytes[7]={0xdd,0xa5,3,0,0xff,0xfd,0x77};
  explicit Read(bool cells) {
    if(cells){bytes[2]=4;bytes[5]=0xfc;}
  }
};
struct Snapshot {
  wire::Pack pack;
  uint64_t basic=0,cells=0;
  uint32_t frames=0, bad=0, timeouts=0;
  void offline() {basic=cells=0;pack={};}
  void apply(Acquisition &bus) const {
    bus.pack=pack;
    bus.lastBasic=basic;
    bus.cellsAt=cells;
    bus.jbd.frames=frames;
    bus.jbd.bad=bad;
    bus.jbd.timeouts=timeouts;
    bus.jbd.last=basic>cells ? basic : cells;
  }
};
struct Receiver {
  wire::Jbd parser;
  bool fourOnly=true;
  Snapshot sample;
  uint8_t expected=0;
  uint64_t asked=0;
  void arm(const Read &r,uint64_t now){
    expected=r.bytes[2];asked=now;parser.n=0;
  }
  void reset() {expected=0;parser.n=0;sample.offline();}
  bool expire(uint64_t now) {
    if(!expected || now-asked<1400)return false;
    ++sample.timeouts;
    expected=0;
    return true;
  }
  bool feed(const uint8_t *data,size_t length,uint64_t at) {
    if(!expected || at<asked || expire(at)) return false;
    for(size_t i=0;i<length;++i){
      const int result=parser.feed(data[i]);
      if(!result)continue;
      const auto *b=parser.bytes;
      wire::Pack temp=sample.pack;
      if(result<0 || b[1]!=expected || !temp.parse(expected,b+4,b[3]) ||
         (expected==3 && ((fourOnly ? temp.series!=4 : temp.series<1 || temp.series>32) || !temp.v || temp.fets>3)) ||
         (expected==4 && temp.count!=(fourOnly ? 4 : sample.pack.series))){
        ++sample.bad;
        continue;
      }
      sample.pack=temp;
      if(expected==3)sample.basic=at;else sample.cells=at;
      ++sample.frames;expected=0;
      return true;
    }
    return false;
  }
};
} // namespace heltec
