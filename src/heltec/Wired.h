#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace wired {
// K1 is managed by Relay (schedule and one-shot). All four inputs are active LOW.
constexpr int inverter=47, heater=48, auxiliary1=39, auxiliary2=42;
constexpr int permissive=41, oneWire=2;
struct Switch {
  uint64_t since=0,last=0;
  bool sample(bool closed, uint64_t now) {
    if(!closed || !last || now-last>250)since=0;
    last=now;
    if(!closed)return false;
    if(!since)since=now;
    return now-since>=100;
  }
};

// One bus, externally powered DS18B20s. Sort ROMs so the UI label stays
// paired to each probe even if the bus search order changes. Require the
// full configured set, never silently move the ambient probe to slot 1.
struct ProbeBus {
  uint8_t rom[2][8]={};
  bool bound=false, converting=false;
  uint64_t started=0;

  template<class WirePort,class PlantState>
  void cycle(WirePort &port,PlantState &state,int count,uint64_t now) {
    for(int i=0;i<2;i++)state.probe[i].at=0;
    if(count<1 || count>2){converting=false;return;}
    uint8_t found[3][8]={};
    port.reset_search();
    for(int i=0;i<count;++i){
      if(!port.search(found[i]) || found[i][0]!=0x28 ||
         port.crc8(found[i],7)!=found[i][7]){converting=false;return;}
    }
    if(port.search(found[count])){converting=false;return;}
    if(count==2){
      int delta=memcmp(found[0],found[1],8);
      if(!delta){converting=false;return;}
      if(delta>0){
        memcpy(found[2],found[0],8);memcpy(found[0],found[1],8);memcpy(found[1],found[2],8);
      }
    }
    if(!bound){
      memcpy(rom,found,sizeof rom);
      for(int i=0;i<count;++i) for(int j=0;j<8;++j)
        snprintf(&state.romLabel[i][2*j],3,"%02X",unsigned(rom[i][j]));
      bound=true;
    }
    if(memcmp(rom,found,count*8)){converting=false;return;}
    if(converting && now-started>=750 && now-started<=2500) {
      for(int i=0;i<count;++i){
        if(!port.reset())break;
        port.select(rom[i]);port.write(0xbe);
        uint8_t d[9];for(auto &x:d)x=port.read();
        float t=int16_t(uint16_t(d[0]) | (uint16_t(d[1])<<8))/16.f;
        if(port.crc8(d,8)==d[8] && (d[4]&0x9f)==0x1f && d[5]==0xff &&
           d[7]==0x10 && t>=-40 && t<=80) {
          state.probe[i].value=t;state.probe[i].at=now;
        }
      }
    }
    converting=port.reset();
    if(converting){port.skip();port.write(0x44);started=now;}
    else for(auto &p:state.probe)p.at=0;
  }
};
}
