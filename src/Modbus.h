#pragma once
#include "Outputs.h"

// MBAP requests, unit 1. No register is wired directly to a physical output.
struct RegisterMap {
  static uint16_t scaled(float v,float factor=1) {
    return std::isfinite(v) && fabsf(v*factor)<32767 ? uint16_t(int16_t(lroundf(v*factor))) : 0x8000;
  }
  static size_t reply(uint8_t *s,const Config &cfg,const Acquisition &bus,Relay &r) {
    if(wire::be(s+2)!=0 || wire::be(s+4)!=6 || s[6]!=1)return 0;
    auto exception=[s](int n){s[5]=3;s[7]|=128;s[8]=n;return 9;};
    uint16_t base=wire::be(s+8),n=wire::be(s+10);
    if(s[7]==6){
      if(!cfg.plant.ackRegister || base!=100)return exception(2);
      if(n!=1)return exception(3);
      r.ack();return 12;
    }
    if(s[7]!=3 && s[7]!=4)return exception(1);
    bool ok=bus.bmsOK();
    uint16_t m[]={1,scaled(ok?bus.pack.soc:NAN),scaled(ok?bus.pack.v:NAN,100),
      scaled(ok?bus.pack.a:NAN,100),scaled(bus.fresh(1)?bus.samples[1].value:NAN),
      scaled(r.coldest,10),scaled(r.hottest,10),scaled(r.probe[0].read(uptimeMs()),10),
      scaled(r.probe[1].read(uptimeMs()),10),scaled(r.ac),scaled(r.dc),r.alarms,r.unacked,
      uint16_t(r.heat),uint16_t(r.aux[0].on),uint16_t(r.aux[1].on),uint16_t(r.active.load()),
      scaled(r.sensed?int(r.confirmed):NAN),scaled(r.etaEmpty,10),scaled(r.etaFull,10),
      scaled(r.cellDelta<0?NAN:r.cellDelta),r.first};
    if(!n || n>125)return exception(3);
    if(size_t(base)+n>sizeof m/sizeof *m)return exception(2);
    s[5]=3+2*n;s[8]=2*n;
    for(int j=0;j<n;++j){s[9+2*j]=m[base+j]>>8;s[10+2*j]=m[base+j];}
    return 9+2*n;
  }
};
#ifdef ARDUINO_ARCH_ESP32
#include <WiFi.h>
struct Modbus {
  WiFiServer server{502};
  WiFiClient peer;
  uint8_t frame[64]={};
  size_t used=0;
  uint32_t last=0;
  bool started=false;
  void run(bool allowed,const Config &cfg,Acquisition &bus,Relay &r) {
    if(!cfg.plant.modbus)return;
    if(!allowed){
      if(started){peer.stop();server.end();started=false;}
      return;
    }
    if(!started){server.begin();started=true;}
    if(!peer.connected() || millis()-last>3000){
      peer.stop();peer=server.available();used=0;last=millis();
      if(!peer)return;
    }
    while(used<12 && peer.available()){
      int b=peer.read();if(b<0)return;
      frame[used++]=b;
      if(used==6 && wire::be(frame+4)!=6){peer.stop();return;}
    }
    if(used==12){
      size_t size=RegisterMap::reply(frame,cfg,bus,r);
      if(!size || peer.write(frame,size)!=size)peer.stop();
      used=0;last=millis();
    }
  }
};
#endif
