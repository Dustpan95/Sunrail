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
static void coldCharge(){
  Config c;
  auto &p=c.plant;
  p.heater=1;p.shed=1;
  auto &a=p.rule[0];a.first=1;a.level=60;a.onDelay=0;
  Relay r;
  Acquisition b;
  // JBD 03 payload: 13 V, 75%, two NTCs at -1 C, discharge only.
  uint8_t raw[27]={5,20};
  raw[17]=32;raw[19]=75;raw[20]=2;raw[21]=4;raw[22]=2;
  raw[23]=raw[25]=10;raw[24]=raw[26]=161;
  assert(b.pack.parse(3,raw,sizeof raw) && b.pack.protect==32 && b.pack.temps[0]==-1);
  auto scan=[&](int seconds=1,bool blocked=false){
    clockMs+=seconds*1000ULL;
    b.lastBasic=clockMs;
    r.sample(c,b,blocked,false,false);
  };
  scan();scan(31);
  assert(!p.heatCold && !r.heat && !r.heaterPermit && r.chargeColdOnly);
  p.heatCold=1;
  scan();scan(9);assert(!r.heat);
  scan();assert(r.heat && r.heaterPermit && !r.permit && r.shedNow);
  assert(r.aux[0].demand && !r.aux[0].on && !r.command("aux1.hand",p,false));
  assert(!b.chargeAllowed(true) && !b.writing() && (r.alarms&8));
  DynamicJsonDocument live(2048);
  r.reportPlant(live.to<JsonObject>(),c,b);
  assert(!live.overflowed() && live["heater_permit"]==true && live["charge_cold_only"]==true && live["permit"]==false);
  b.pack.protect=0;b.pack.fets=3;b.pack.temps[0]=b.pack.temps[1]=6;
  scan();assert(r.heat && !r.chargeColdOnly && r.permit && b.chargeAllowed(true));
  b.pack.protect=32;b.pack.fets=2;
  scan();assert(r.heat && !r.aux[0].on);
  b.pack.protect|=128;scan();assert(!r.heat && !r.heaterPermit);
  for(unsigned mask=0;mask<=0xffff;++mask){
    b.pack.protect=mask;scan(0);
    assert(r.chargeColdOnly==(mask==32) && r.heaterPermit==(mask==0 || mask==32));
    assert(r.permit==(mask==0) && bool(r.alarms&8)==bool(mask));
  }
  b.pack.protect=32;
  for(int f=0;f<256;++f){
    b.pack.fets=f;scan();
    assert(r.heaterPermit==(f==2) && !r.permit && !b.chargeAllowed(true));
  }
  b.pack.fets=2;
  b.pack.temps[0]=b.pack.temps[1]=p.heatOff;
  scan();scan(31);assert(!r.heat); // a latched warning cannot force demand
  b.pack.temps[0]=b.pack.temps[1]=-1;
  scan();assert(r.heat);
  clockMs+=6000;r.sample(c,b,false,false,false);
  assert(!r.chargeColdOnly && !r.heaterPermit && !r.heat);
  b.pack.soc=p.reserve;scan();assert(!r.heaterPermit);
  b.pack.soc=75;scan(1,true);assert(!r.heaterPermit);
  r.ioFault=true;scan();assert(!r.heaterPermit);r.ioFault=false;
  r.command("heater.off",p,false);scan();scan(31);assert(!r.heat);
  r.command("heater.auto",p,false);scan();scan(10);assert(r.heat);
  b.pack.temps[0]=b.pack.temps[1]=p.highTrip;
  scan();assert(!r.heat && r.trip);
  p.probes=1;
  for(int mode=1;mode<=4;++mode){
    p.heater=mode;
    Relay q;
    b.pack.temps[0]=b.pack.temps[1]=1;
    for(int j=0;j<12;++j){
      b.lastBasic=clockMs+=1000;
      q.probe[0].at=clockMs;q.probe[0].value=2;
      q.sample(c,b,false,false,false);
    }
    assert(q.heat);
    b.lastBasic=clockMs+=3500;
    q.sample(c,b,false,false,false);
    assert(q.heat==(mode==1));
  }
  std::cout<<"Cold charge passed: JBD 03, 65536 protection masks, 256 FET states, isolated heating and recovery.\n";
}
static void selectPackProbe(){
  for(int index:{1,2}){
    Config c;
    Acquisition b;
    Relay r;
    c.plant.heater=1;c.plant.packNtc=index;
    b.pack.fets=3;b.pack.series=4;b.pack.soc=75;b.pack.v=13;b.pack.ntc=2;
    auto scan=[&](int cell,int board){
      b.pack.temps[index-1]=cell;b.pack.temps[2-index]=board;
      b.lastBasic=clockMs+=1000;
      r.sample(c,b,false,false,false);
    };
    for(int n=0;n<35;++n)scan(11,-1);
    assert(!r.heat && !r.trip && r.coldest==11);
    scan(1,24);assert(r.heat && !r.trip && r.hottest==1);
    b.pack.ntc=1;scan(1,24);assert(!r.heat && (r.alarms&16));
    b.pack.ntc=3;scan(1,24);assert(!r.heat && (r.alarms&16));
    b.pack.ntc=2;b.pack.protect=0x40;
    for(int n=0;n<35;++n)scan(1,24);
    assert(!r.heat && !r.heaterPermit);
  }
}
int main(){
  clockMs=1000;coldCharge();selectPackProbe();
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
  conf["plant"]["packNtc"]=3;assert(invalid());
  conf["plant"]["packNtc"]=0;
  conf["plant"]["heatCold"]=2;assert(invalid());
  conf["plant"].remove("heatCold");assert(!invalid());
  conf["plant"]["heatOff"]=1;assert(invalid());
  conf["plant"]["heatOff"]=9;conf["plant"]["probes"]=0;assert(invalid());
  conf["plant"]["probes"]=1;conf["relayPin"]=32;assert(invalid());
  conf["relayPin"]=25;conf["plant"]["a"]["first"]=11;assert(invalid());
  conf["plant"]["a"]["first"]="1";assert(invalid());
  std::cout<<"Plant passed: source matrix, hysteresis, trips, stale, timer, manual expiry, diversion, shedding, feedback, alarms, Modbus and NVS.\n";
}
