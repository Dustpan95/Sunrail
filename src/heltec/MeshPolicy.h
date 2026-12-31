#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>

namespace air {
struct Channel {
  uint8_t slot=0,key[32]={};
  bool valid() const {
    if(!slot || slot>104)return false; // US LongFast, one-based
    for(int i=1;i<32;++i)if(key[i]!=key[0])return true;
    return false;
  }
  static int digit(char c) {
    if(c>='0' && c<='9')return c-'0';
    if(c>='A' && c<='F')return c-'A'+10;
    if(c>='a' && c<='f')return c-'a'+10;
    return -1;
  }
  bool parse(const char *s) {
    if(strncmp(s,"MESH-US ",8))return false;
    s+=8;
    unsigned n=0,number=0;
    while(*s>='0' && *s<='9'){
      if(++n>3)return false;
      number=10*number+unsigned(*s++-'0');
    }
    if(!number || number>104 || *s!=' ' || strlen(++s)!=64)return false;
    Channel candidate;
    candidate.slot=number;
    for(int i=0;i<32;++i){
      const int hi=digit(s[2*i]),lo=digit(s[2*i+1]);
      if(hi<0 || lo<0)return false;
      candidate.key[i]=(hi<<4)|lo;
    }
    if(!candidate.valid())return false;
    *this=candidate;
    return true;
  }
};
struct Report {
  char text[144]={};
  uint32_t flags=0;
  uint64_t at=0;
   template<class Bus> void fill(const Bus &bus,uint64_t now){
    at=now;
    const auto &p=bus.pack;
    char battery[72]="BMS ?",pv[44]="PV ?";
    const bool b=bus.bmsOK(),solar=bus.fresh(0) && bus.fresh(1);
    flags=0;
    text[0]=0;
    if(!b && !solar)return;
    if(b){
      flags=0x10000u|p.protect;
      snprintf(battery,sizeof battery,"%u%% %.2fV %+.1fA BMS %04X",p.soc,p.v,p.a,p.protect);
      if(p.ntc>=2)snprintf(battery+strlen(battery),sizeof battery-strlen(battery),
        " NTC %.1f/%.1fC",p.temps[0],p.temps[1]);
    }
    if(solar)snprintf(pv,sizeof pv,"PV %.1fV %.0fW",bus.samples[0].value,bus.samples[1].value);
    if(bus.fresh(6))flags|=0x20000u|(uint32_t(bus.samples[6].value)<<18);
    snprintf(text,sizeof text,"SR %s %s",battery,pv);
    if(flags&0x20000u)snprintf(text+strlen(text),sizeof text-strlen(text)," VE %u",unsigned(flags>>18));
  }
};
struct Pace {
  uint64_t last=0;
  uint32_t flags=0;
  bool sent=false;
  bool due(const Report &r,uint64_t now) {
    if(!*r.text || now-r.at>2000 ||
       (sent && now-last<(flags==r.flags ? 900000u : 120000u)))return false;
    flags=r.flags;last=now;sent=true;
    return true;
  }
};
} // namespace air
