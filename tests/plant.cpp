#include "Modbus.h"
#include <cassert>
#include <iostream>

static Acquisition bus;
static Config cfg;
static bool contact=false;
static void good(Relay &r,int b,int e,int sec=1){
  clockMs+=sec*1000ULL;
  bus.lastBasic=clockMs;
  for(auto &s:bus.samples){s.at=clockMs;s.flag=0;}
  bus.pack.temps[0]=bus.pack.temps[1]=b;
  r.probe[0].at=clockMs;r.probe[0].value=e;
  r.sample(cfg,bus,false,contact,r.resume);
}
int main(){
  clockMs=0xffffffffULL-1000;
  auto &p=cfg.plant;
  p.probes=1;
  bus.pack.fets=3;bus.pack.series=4;bus.pack.soc=75;bus.pack.v=13;
  bus.pack.ntc=2;bus.pack.capacity=100;bus.pack.remaining=75;bus.pack.a=-5;
  for(int m=0;m<5;++m)for(int b:{2,10})for(int e:{2,10}){
    Relay r;p.heater=m;
    for(int j=0;j<12;++j)good(r,b,e);
    assert(r.heat==(m==1?b==2:m==2?e==2:m==3?(b==2||e==2):m==4?(b==2&&e==2):false));
    assert(fabs(r.etaEmpty-10)<0.001);
    if(m>=2){
      clockMs+=4000;
      bus.lastBasic=clockMs;r.sample(cfg,bus,false,false,false);
      assert(!r.heat && (r.alarms&16));
    }
  }
  Relay r;
  p.heater=3;
  good(r,25,25);assert(!r.trip && !r.heat);
  for(int i=0;i<12;++i)good(r,2,8);
  good(r,6,8);assert(r.heat);
  good(r,9,9);assert(!r.heat);
  for(int i=0;i<32;++i)good(r,1,5);
  assert(r.heat);good(r,1,18);assert(!r.heat && r.trip);
  good(r,1,5);assert(r.trip);
  assert(!r.command("plant.reset",p,true));
  assert(r.command("plant.reset",p,false));
  good(r,1,12);assert(r.trip);
  r.command("plant.reset",p,false);
  p.heatMinutes=1;
  for(int i=0;i<94;++i)good(r,1,1);
  assert(!r.heat && r.trip);
  r.command("plant.reset",p,false);
  for(int i=0;i<35;++i)good(r,1,1);
  assert(r.heat);
  bus.pack.protect=8;good(r,1,1);assert(!r.heat);
  bus.pack.protect=0;
  bus.pack.ntc=1;good(r,1,1);assert(!r.heat && (r.alarms&16));
  bus.pack.ntc=2;
  auto &a=p.rule[0];a.first=1;a.level=70;a.second=3;a.other=50;
  a.onDelay=2;a.offDelay=1;a.minRest=0;a.minRun=0;
  bus.pack.a=6;
  good(r,5,5);assert(!r.aux[0].on);
  good(r,5,5);good(r,5,5);assert(r.aux[0].on);
  bus.pack.a=-1;good(r,5,5);good(r,5,5);assert(!r.aux[0].on);
  a.either=1;
  for(int i=0;i<4;++i)good(r,5,5);
  assert(r.aux[0].on);
  bus.pack.soc=25;good(r,5,5);assert(!r.aux[0].on);
  assert(!r.command("aux1.hand",p,false));
  bus.pack.soc=60;good(r,5,5);p.handSec=5;
  assert(!r.command("aux1.hand",p,true));
  assert(r.command("aux1.hand",p,false));
  for(int i=0;i<4;++i)good(r,5,5);
  assert(r.aux[0].on);
  a.minRun=300;a.offDelay=30;
  good(r,5,5);assert(!r.aux[0].on && !r.aux[0].mode);
  a.minRun=0;a.offDelay=1;
  cfg.relayMode=1;cfg.schedule=true;p.feedback=p.meters=p.loadGuard=1;
  p.quietSec=5;p.shed=1;p.shedDelay=2;
  r.drive=[](bool on){contact=on;};r.ready=true;
  assert(r.operate(cfg,"inverter.on"));
  r.sensed=r.confirmed=true;r.ac=120;r.dc=140;
  setenv("TZ","UTC0",1);tzset();
  time_t t=1767225600+3600;
  good(r,5,5);r.tick(cfg,bus,t,true,false);assert(contact && r.deferred);
  r.ac=1;r.dc=10;
  for(int i=0;i<7;++i){good(r,5,5);r.tick(cfg,bus,++t,true,false);}
  assert(!contact && r.resume && r.idleWh>0);
  r.confirmed=false;good(r,5,5);assert(r.savedWh>0);
  assert(r.operate(cfg,"inverter.on"));
  bus.pack.soc=15;
  for(int i=0;i<15;++i){good(r,5,5);r.tick(cfg,bus,++t,true,false);}
  assert(!contact && !r.resume && r.shedNow && (r.alarms&1) && r.unacked);
  assert(!r.operate(cfg,"inverter.on"));
  uint8_t s[64]={0,1,0,0,0,6,1,4,0,0,0,22};
  assert(RegisterMap::reply(s,cfg,bus,r)==53 && wire::be(s+11)==15);
  s[5]=6;s[7]=3;s[8]=s[9]=255;s[10]=0;s[11]=2;
  assert(RegisterMap::reply(s,cfg,bus,r)==9 && s[8]==2);
  s[5]=6;s[7]=6;s[8]=0;s[9]=100;s[11]=1;
  assert(RegisterMap::reply(s,cfg,bus,r)==9 && r.unacked);
  s[5]=6;s[7]=6;s[8]=0;p.ackRegister=p.modbus=1;
  assert(RegisterMap::reply(s,cfg,bus,r)==12 && !r.unacked && r.alarms);
  DynamicJsonDocument d(2048);
  r.reportPlant(d.to<JsonObject>(),cfg,bus);
  assert(!d.overflowed() && measureJson(d)<1500);
  DynamicJsonDocument conf(8192);
  cfg.newAccessKey();strcpy(cfg.admin,"test-only-1234");strcpy(cfg.ssid,"bench");cfg.restartSoc=30;
  cfg.write(conf.to<JsonObject>(),true);
  Config copy;
  assert(copy.read(conf.as<JsonObject>()) && copy.plant.same(p));
  assert(cfg.store() && copy.load(true) && copy.plant.same(p));
  auto invalid=[&](){Config x;return !x.read(conf.as<JsonObject>());};
  conf["plant"]["heatOff"]=1;assert(invalid());
  conf["plant"]["heatOff"]=9;conf["plant"]["probes"]=0;assert(invalid());
  conf["plant"]["probes"]=1;conf["relayPin"]=32;assert(invalid());
  conf["relayPin"]=25;conf["plant"]["a"]["first"]=11;assert(invalid());
  conf["plant"]["a"]["first"]="1";assert(invalid());
  std::cout<<"Plant passed: source matrix, hysteresis, trips, stale, timer, manual expiry, diversion, shedding, feedback, alarms, Modbus and NVS.\n";
}
