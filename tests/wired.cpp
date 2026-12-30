// Compiled independently of the Bluetooth monitor test, also in tools/test.sh.
#define SUNRAIL_HELTEC
#define SUNRAIL_WIRED
#include "Outputs.h"
#include "heltec/Wired.h"
#include <cassert>
#include <iostream>
#include <set>

struct ThermBus {
  int count=2,idx=0,sel=0,k=0;
  bool reverse=false,badData=false,badRom=false,changed=false;
  int raw[2]={-32,320};
  uint8_t scratch[9]={0,0,0,0,0x7f,0xff,12,0x10};
  uint8_t crc8(uint8_t *p,int n){
    uint8_t v=0;
    for(int i=0;i<n;++i)for(int j=0;j<8;++j){
      bool bit=(v^(p[i]>>j))&1;v>>=1;if(bit)v^=0x8c;
    }
    return v;
  }
  void reset_search(){idx=0;}
  bool search(uint8_t *a){
    if(idx==count)return false;
    a[0]=0x28;a[1]=1+(reverse?count-1-idx:idx);
    a[3]=changed;
    a[7]=crc8(a,7)^badRom;++idx;return true;
  }
  bool reset(){return count;}
  void skip(){}
  void select(uint8_t *rom){sel=rom[1]-1;assert(sel==0||sel==1);}
  void write(int c){
    if(c==0x44)return;
    assert(c==0xbe);
    scratch[0]=raw[sel]&255;scratch[1]=uint16_t(raw[sel])>>8;
    scratch[8]=crc8(scratch,8)^badData;k=0;
  }
  uint8_t read(){assert(k<9);return scratch[k++];}
};
static void configuration(){
  Config cfg;assert(cfg.load() && cfg.bms && cfg.relayLow && !cfg.relayMode && !cfg.plant.outputs());
  assert(!strcmp(cfg.storageKey(),"v3wired"));
  std::set<int> pins={cfg.vrx,cfg.vtx,cfg.brx,cfg.btx,cfg.relayPin,wired::heater,
    wired::auxiliary1,wired::auxiliary2,wired::oneWire,wired::permissive};
  assert(pins.size()==10 && cfg.relayPin==wired::inverter);
  DynamicJsonDocument d(8192);cfg.write(d.to<JsonObject>());
  assert(d["wired"]==true && !d.containsKey("bleMac") && !d.containsKey("admin"));
  auto valid=[&]{Config copy=cfg;return copy.read(d.as<JsonObject>());};
  assert(valid());
  for(auto key:{"vrx","vtx","brx","btx","relayPin"}){
    int old=d[key];d[key]=1;assert(!valid());d[key]=old;
  }
  for(auto key:{"bmsWrite","veWrite"}){d[key]=true;assert(valid());d[key]=false;}
  d["limitCap"]=31;assert(!valid());d["limitCap"]=20;assert(valid());d["limitCap"]=0;
  d["relayLow"]=false;assert(!valid());d["relayLow"]=true;
  d["plant"]["ambient"]=1;assert(!valid());
  d["plant"]["probes"]=2;d["plant"]["heater"]=3;d["relayMode"]=1;
  d["plant"]["a"]["first"]=1;d["plant"]["b"]["first"]=6;
  d["bms"]=false;assert(!valid());d["bms"]=true;
  Config candidate=cfg;assert(candidate.read(d.as<JsonObject>()) && candidate.store());
  Config next;assert(next.load() && next.plant.ambient && next.plant.outputs() && next.relayMode==1);
  std::cout<<"Wired pin budget, config locks and NVS round trip passed.\n";
}
static void migration(){
  DynamicJsonDocument old(8192);
  assert(!deserializeJson(old,wiredRecord));
  old.remove("wired");
  old["brx"]=-1;old["btx"]=-1;old["bleMac"]="";old["inputs"]=true;
  old["bleType"]=0;old["bms"]=false;PlantConfig legacy;legacy.oled=1;
  legacy.write(old["plant"].to<JsonObject>());old["plant"].remove("ambient");
  old["relayMode"]=0;old["relayPin"]=25;old["relayLow"]=false;
  old["name"]="Heltec legacy";old["ssid"]="simulated";
  old["inverterEfficiency"]=88;
  wiredRecord.clear();saved.clear();serializeJson(old,saved);
  const auto original=saved;
  Config c;
  assert(!c.load(true));
  failRead=true;assert(!c.load());failRead=false;
  assert(c.load() && !c.bms && !c.relayMode && !c.plant.outputs());
  assert(c.brx==6 && c.btx==7 && c.relayPin==47 && c.relayLow);
  assert(c.inverterEfficiency==88 && !strcmp(c.ssid,"simulated"));
  assert(!strcmp(c.name,"Heltec legacy") && saved==original && wiredRecord.empty());
  c.bms=true;
  failCommit=true;assert(!c.store() && saved==original && wiredRecord.empty());
  failCommit=false;assert(c.store() && !wiredRecord.empty() && saved==original);
  Config next;assert(next.load() && next.bms && !strcmp(next.admin,c.admin));
  wiredRecord="invalid";
  assert(!next.load() && saved==original && handles==0);
  std::cout<<"Legacy migration, failed save and separate wired key passed.\n";
}
static void sensors(){
  wired::ProbeBus probes;
  ThermBus w;
  Relay r;
  auto scan=[&]{clockMs+=1000;probes.cycle(w,r,2,clockMs);};
  scan();assert(!r.probe[0].at);
  w.reverse=true;scan();
  assert(r.probe[0].read(clockMs)==-2 && r.probe[1].read(clockMs)==20);
  assert(strlen(r.romLabel[0])==16 && strcmp(r.romLabel[0],r.romLabel[1])<0);
  w.badData=true;scan();assert(!r.probe[0].at);w.badData=false;
  w.raw[0]=85*16;scan();assert(!r.probe[0].at);w.raw[0]=0;
  for(int i:{0,1,3}){w.count=i;scan();assert(!r.probe[0].at && !r.probe[1].at);}
  w.count=2;w.changed=true;scan();scan();assert(!r.probe[0].at);
  w.changed=false;w.badRom=true;scan();assert(!r.probe[0].at);
  w.badRom=false;scan();assert(!r.probe[0].at);scan();assert(r.probe[0].at);
  clockMs+=4000;assert(!std::isfinite(r.probe[0].read(clockMs)));
  probes.cycle(w,r,2,clockMs);assert(!r.probe[1].at);
  wired::ProbeBus single;w.count=1;
  single.cycle(w,r,1,clockMs);clockMs+=1000;single.cycle(w,r,1,clockMs);
  assert(r.probe[0].at && !r.probe[1].at);
  std::cout<<"OneWire enumeration, ROM identity, CRC, 85 C, missing, stale and extra sensors passed.\n";
}
static bool output=false;
static void interlock(){
  Config cfg; auto &p=cfg.plant; p.heater=2;p.probes=2;p.ambient=1;p.heatCold=1;
  p.auxRemote=1; cfg.remote=true;
  Relay r; Acquisition bus; wired::Switch sw;
  auto &b=bus.pack;b.soc=77;b.v=13;b.series=4;b.fets=2;b.protect=32;
  clockMs=0xffffff00ULL;
  auto run=[&](bool closed,int n){
    while(n--){
      clockMs+=100;
      r.setSwitch(sw.sample(closed,clockMs));
      bus.lastBasic=clockMs;r.probe[0].at=r.probe[1].at=clockMs;
      r.probe[0].value=-3;r.probe[1].value=32;
      r.sample(cfg,bus,false,false,false);
      if(!closed)assert(!r.heat && !r.heaterPermit);
    }
  };
  run(false,140);assert(!strcmp(r.heatReason,"switch_open"));
  run(true,1);assert(!r.heatSwitch);run(false,1);run(true,110);assert(r.heat);
  run(false,1);
  assert(dispatch("heater.auto",cfg,bus,r,true)==Outcome::PlantCommand);
  run(false,350);assert(!r.heat);
  run(true,95);assert(!r.heat);run(true,10);assert(r.heat);
  b.protect=0xa0;run(true,1);assert(!r.heat);
  b.protect=0;b.fets=3;run(true,310);assert(r.heat);
  clockMs+=500;run(true,1);assert(!r.heatSwitch && !r.heat);
  run(true,310);assert(r.heat);
  p.ambient=0;run(true,1);assert(!r.heat && r.trip);
  p.rule[0].first=p.rule[1].first=1; p.rule[0].level=p.rule[1].level=90;
  run(false,400);
  for(auto cmd:{"aux1.hand","aux2.hand"})assert(dispatch(cmd,cfg,bus,r,true)==Outcome::PlantCommand);
  run(false,110);assert(r.aux[0].on && r.aux[1].on && !r.heat);
  clockMs+=6100;r.sample(cfg,bus,false,false,false);assert(!r.aux[0].on && !r.aux[1].on);
  cfg.relayMode=1;cfg.relayWrite=true;r.ready=true;r.drive=[](bool state){output=state;};
  assert(dispatch("inverter.on",cfg,bus,r,true)==Outcome::Output && output);
  assert(dispatch("inverter.off",cfg,bus,r,false)==Outcome::Output && !output);
  for(auto op:{"bms.charge_off","victron.disable","victron.limit.2","heater.on","switch.on"})
    for(bool net:{false,true})assert(dispatch(op,cfg,bus,r,net)==Outcome::Rejected);
  DynamicJsonDocument status(2048);r.reportPlant(status.to<JsonObject>(),cfg,bus);
  assert(!status.overflowed() && status["heat_switch"]==false && status["heater"]==false);
  std::cout<<"SPST, reserved restart, remote bypass, cold protection and all four relay paths passed.\n";
}
int main(){
  configuration();migration();sensors();interlock();
  Acquisition a;
  for(int i=0;i<2048;i++){
    clockMs+=680;a.tick(true,true);
    auto j=Serial1.sent;
    assert(j.size()==7 && (uint8_t)j[1]==0xa5 && (j[2]==3||j[2]==4));
    auto v=Serial2.sent;
    assert(v==":154\n" || v==":451\n" || v.substr(0,2)==":7");
  }
  assert(a.jbd.timeouts && a.ve.timeouts);
  std::cout<<"Both serial pollers stayed read-only through 2048 missed replies.\n";
}
