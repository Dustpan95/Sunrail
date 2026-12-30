#include "Outputs.h"
#include "heltec/Wired.h"
#include <cassert>
#include <iostream>
int main(){
  Config c;
  assert(c.load() && !c.relayMode && !c.remote && !c.plant.outputs());
  DynamicJsonDocument d(8192);
  c.write(d.to<JsonObject>());
  assert(!strcmp(d["profile"],sunrail::Profile));
  auto reads=[&]{Config copy=c;return copy.read(d.as<JsonObject>());};
  assert(reads());
  d["profile"]="other";
  assert(!reads());
  d["profile"]=sunrail::Profile;
  Acquisition bus;
  Relay r;
#ifdef SUNRAIL_VICTRON
  assert(!veRecord.empty() && saved.empty() && !c.bms);
  d["bms"]=true; assert(!reads()); d["bms"]=false;
  d["relayMode"]=1; assert(!reads()); d["relayMode"]=0;
  d["plant"]["probes"]=1; assert(!reads());
  assert(dispatch("victron.read",c,bus,r,true)==Outcome::Rejected);
  c.remote=true;
  for(auto op:{"bms.read","bms.both_on","inverter.read","inverter.on","heater.auto","victron.limit.1","plant.read"})
    for(bool mqtt:{false,true})assert(dispatch(op,c,bus,r,mqtt)==Outcome::Rejected);
  assert(dispatch("victron.read",c,bus,r,true)==Outcome::Read);
  c.remote=false;
  for(int i=0;i<500;i++){clockMs+=700; bus.tick(true,true);}
  assert(Serial1.sent.empty());
  // Emulate an older full WROOM. A trial boot must leave the original intact.
  c.bms=true;c.bmsWrite=true;c.veWrite=true;c.relayMode=1;c.plant.heater=1;
  strlcpy(c.ssid,"import-test",sizeof c.ssid);
  strlcpy(c.host,"test.invalid",sizeof c.host);c.plant.tls=1;
  c.write(d.to<JsonObject>(),true);
  serializeJson(d,saved);veRecord.clear();
  auto before=saved;auto n=writes;
  Config trial;
  assert(trial.load(true) && writes==n && saved==before && veRecord.empty());
  assert(!trial.bms && !trial.veWrite && !trial.bmsWrite && !trial.relayMode && !trial.plant.outputs());
  assert(!strcmp(trial.ssid,c.ssid) && !strcmp(trial.admin,c.admin) && trial.plant.tls==1);
  assert(trial.store() && !veRecord.empty() && saved==before);
  Config loaded;
  assert(loaded.load(true) && !loaded.bms && !strcmp(loaded.ssid,c.ssid));
  std::cout<<"Victron settings isolation, legacy import, command exclusions and silent JBD passed.\n";
#else
  assert(c.bms && !saved.empty() && veRecord.empty());
  d["plant"]["heater"]=1;
  assert(reads());
  d["vrx"]=13;assert(!reads());
  d["plant"]["heater"]=0;assert(reads());
  c.plant.heater=1;c.plant.heatCold=1;
  auto &b=bus.pack;
  b.soc=80;b.v=13;b.series=4;b.fets=2;b.protect=32;
  b.ntc=2;b.temps[0]=b.temps[1]=-2;
  wired::Switch sw;
  clockMs=0xffffff00ULL;
  auto run=[&](bool closed,int ticks){
    while(ticks--){
      clockMs+=100;bus.lastBasic=clockMs;
      r.setSwitch(sw.sample(closed,clockMs));
      r.sample(c,bus,false,false,false);
    }
  };
  run(false,400);assert(!r.heat && !r.heaterPermit);
  run(true,400);assert(r.heat && r.chargeColdOnly && !r.permit);
  run(false,1);assert(!r.heat && !r.heaterPermit);
  run(true,1);assert(!r.heatSwitch && !r.heat);
  run(true,400);assert(r.heat);
  b.protect=0xa0;run(true,1);assert(!r.heat);
  std::cout<<"Full WROOM GPIO13 conflict, open switch, debounce, cold-only heat and trip passed.\n";
#endif
}
