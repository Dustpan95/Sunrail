#include "Outputs.h"
#include <cassert>
#include <iostream>
static int closes, opens;
static void contact(bool on) { on ? ++closes : ++opens; }

int main() {
  setenv("TZ","UTC0",1); tzset();
  Config cfg;
  cfg.relayMode=1;
  Acquisition bus;
  bus.pack.series=4;
  bus.pack.fets=3;
  bus.pack.soc=25;
  const time_t day=1767225600; // Jan 1 2026 00:00 UTC
  clockMs=(1ULL<<32)-20000;
  auto step=[&](Relay &r,time_t t,bool fresh=true,bool blocked=false) {
    clockMs+=60000;
    if (fresh) bus.lastBasic=clockMs;
    r.tick(cfg,bus,t,true,blocked);
  };
  for(int fault=0;fault<14;++fault) {
    Relay r;
    r.ready=true; r.drive=contact;
    opens=closes=0;
    cfg.schedule=true;
    assert(r.operate(cfg,"inverter.on"));
    r.tick(cfg,bus,day+3600,false,false);
    assert(r.active && !r.clockOK);
    for(int m=59;m<240;++m) step(r,day+m*60);
    assert(!r.active && r.resume && opens==1 && closes==1);
    if (fault==1) assert(r.operate(cfg,"inverter.off"));
    if (fault==2) bus.pack.soc=24;
    if (fault==3) bus.pack.protect=1;
    if (fault==4) bus.pack.fets=1;
    if (fault==5) bus.pack.series=8;
    if (fault==6) bus.pack.soc=255;
    if (fault==7) bus.pack.fets=255;
    if (fault==8) bus.control.start(true,clockMs);
    if (fault==9) r.tick(cfg,bus,0,false,false);
    if (fault==10) step(r,day+238*60);
    step(r,day+(fault==11 ? 241:240)*60,fault!=12,fault==13);
    assert(!r.resume && r.active==(fault==0));
    bus.control.cancel();
    bus.pack.series=4; bus.pack.fets=3; bus.pack.soc=25; bus.pack.protect=0;
    step(r,day+242*60);
    assert(closes==(fault ? 1:2));
  }
  // A reboot in the window has no restoration ownership. No pulses or cold starts.
  Relay r;
  r.ready=true; r.drive=contact;
  for(int m=90;m<=240;++m) step(r,day+m*60);
  assert(!r.active && !r.resume);
  cfg.offMinute=23*60; cfg.onMinute=30;
  assert(r.operate(cfg,"inverter.on"));
  for (int m=241;m<=1470;++m) {
    step(r,day+m*60);
    assert(r.active==(m<1380 || m==1470));
  }
  // US Central. Once through the repeated hour, once across a missing hour.
  setenv("TZ",zones[0],1); tzset();
  for (int month:{3,11}) {
    struct tm date{};
    date.tm_year=126; date.tm_mon=month-1; date.tm_mday=month==3?8:1;
    date.tm_isdst=-1;
    time_t start=mktime(&date);
    cfg.offMinute=75; cfg.onMinute=month==3?150:105;
    Relay dst;
    dst.ready=true; dst.drive=contact;
    closes=opens=0;
    dst.operate(cfg,"inverter.on");
    for(int m=0;m<300;++m) step(dst,start+m*60);
    assert(dst.active && closes==2 && opens==1);
    cfg.relayMode=2;
    for(int m=0;m<300;++m) step(dst,start+86400+m*60);
    assert(closes==2 && opens==1);
    cfg.relayMode=1;
  }
  std::cout<<"Schedule passed: 01-04, midnight, DST, missing time, manual off, restart guards and reboot.\n";
}
