#pragma once
#include "Config.h"
#include "Acquisition.h"

// All durations use monotonic milliseconds. Wall clock only labels events.
struct Delay {
  uint64_t since=0;
  bool held(bool condition,uint64_t now,int seconds) {
    if(!condition){since=0;return false;}
    if(!since)since=now;
    return now-since>=uint64_t(seconds)*1000;
  }
};
struct Probe {
  float value=NAN;
  uint64_t at=0;
  float read(uint64_t now) const {
    return at && now-at<3500 && value>=-40 && value<=80 ? value : NAN;
  }
};
struct Channel {
  bool on=false, demand=false, left=false, right=false;
  int mode=0; // Auto, Off, timed Hand
  uint64_t until=0, changed=0;
  Delay delay;
  void set(bool v,uint64_t now) {
    if(on!=v){on=v;changed=now;}
  }
  static bool condition(int code,int level,int band,const float *values,bool &state) {
    if(!code)return true;
    float v=values[(code-1)/2];
    if(!std::isfinite(v)){state=false;return false;}
    state=code%2 ? v>=level-(state?band:0) : v<=level+(state?band:0);
    return true;
  }
  void tick(const OutputRule &r,const float *values,bool permit,uint64_t now) {
    const bool expired=mode==2 && now>=until;
    if(expired)mode=0;
    bool valid=condition(r.first,r.level,r.band,values,left);
    valid=condition(r.second,r.other,r.band,values,right) && valid;
    demand=valid && r.first && (!r.second?left:r.either?(left||right):(left&&right));
    if(!r.first || !permit || !valid || mode==1 || (expired && !demand)){
      if(mode==2)mode=0;
      delay.since=0;
      set(false,now);
      return;
    }
    bool want=mode==2 || demand;
    if(delay.held(on!=want,now,on?r.offDelay:r.onDelay) &&
       now-changed>=uint64_t(on?r.minRun:r.minRest)*1000) {
      set(want,now);
      delay.since=0;
    }
  }
};
struct Event {
  uint32_t seq, utc, seconds;
  const char *text;
  int value;
};
struct Plant {
  Probe probe[2];
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
  bool heatSwitch=false;
  char romLabel[2][17]={};
  void setSwitch(bool closed){
    if(closed!=heatSwitch)log("heat switch",closed);
    heatSwitch=closed;
    if(!closed)heatReady.since=0;
  }
#endif
  Channel aux[2];
  Delay low, spread, badFeedback, quiet, shedding, heatReady;
  uint16_t alarms=0, unacked=0, first=0;
  int cellDelta=-1;
  bool heat=false, trip=false, heatOff=false, bCold=false, eCold=false;
  bool chargeColdOnly=false, heaterPermit=false;
  bool confirmed=false, sensed=false, permit=false, shedNow=false, unloaded=false;
  bool ioFault=false, rtcOK=false, framOK=false, displayOK=false;
  float ac=NAN, dc=NAN, external=NAN, coldest=NAN, hottest=NAN;
  float average=NAN, etaFull=NAN, etaEmpty=NAN, sag=NAN;
  double idleWh=0, savedWh=0, usedAh=0;
  uint64_t heatChanged=0,last=0,lastBasicSeen=0;
  float priorV=0, priorA=0;
  const char *heatReason="disabled";
  Event events[32]={};
  uint32_t sequence=0;
  void log(const char *text,int value=0) {
    time_t t=time(nullptr);
    events[sequence%32]={sequence+1,t>=1704067200?uint32_t(t):0,
                         uint32_t(uptimeMs()/1000),text,value};
    ++sequence;
  }
  void recordCommand(const char *op,bool mqtt) {
    // Intern only known operation names. Never retain an HTTP or broker buffer.
    static const char *const commands[]={"victron.enable","victron.disable","bms.charge_on",
      "bms.charge_off","bms.discharge_on","bms.discharge_off","bms.charge_only","bms.supply_only",
      "bms.both_on","inverter.pulse","inverter.on","inverter.off"};
    for(auto name:commands)if(!strcmp(op,name)) {log(name,mqtt);return;}
    if(!strncmp(op,"victron.limit.",14))log(mqtt?"mqtt limit":"web limit",atoi(op+14));
  }
  void history(JsonArray a) const {
    for(unsigned i=0;i<32 && i<sequence;++i){
      const auto &e=events[(sequence-1-i)%32];
      auto row=a.createNestedArray();
      row.add(e.seq);row.add(e.utc);row.add(e.seconds);row.add(e.text);row.add(e.value);
    }
  }
  void ack() { log("ack",unacked);unacked=0;if(!alarms)first=0; }
  void alarm(uint16_t next) {
    uint16_t rise=next & ~alarms;
    if(!first && rise)first=rise & -rise;
    unacked|=rise;
    if(alarms!=next)log("alarms",next);
    alarms=next;
    if(!alarms && !unacked)first=0;
  }
  bool command(const char *op,const PlantConfig &p,bool mqtt) {
    if(mqtt && !p.auxRemote)return false;
    if(!strcmp(op,"plant.ack")){ack();return true;}
    if(!strcmp(op,"plant.reset") && !mqtt && !heat){
      trip=false; log("trip reset");return true;
    }
    if(!strcmp(op,"heater.off") || !strcmp(op,"heater.auto")){
      if(!p.heater)return false;
      heatOff=!strcmp(op,"heater.off");
      log(heatOff?"heater off":"heater auto");return true;
    }
    for(int i=0;i<2;++i)if(p.rule[i].first){
      const char *ops[][3]={{"aux1.auto","aux1.off","aux1.hand"},{"aux2.auto","aux2.off","aux2.hand"}};
      for(int m=0;m<3;++m)if(!strcmp(op,ops[i][m])){
        if(m==2 && !permit)return false;
        aux[i].mode=m;
        aux[i].until=uptimeMs()+1000ULL*p.handSec;
        log(i?"aux2 mode":"aux1 mode",m);return true;
      }
    }
    return false;
  }
  void thermal(const PlantConfig &p,const Acquisition &bus,uint64_t now) {
    const auto &b=bus.pack;
    bool useB=p.heater && p.heater!=2, useE=p.heater>=2;
    // With a two-NTC pack keep the board sensor out of cell demand and spread.
    // Refuse a changed sensor count instead of silently shifting assignments.
    const int begin=p.packNtc ? p.packNtc-1 : 0;
    const int end=p.packNtc ? p.packNtc : p.ntcs;
    bool validB=bus.bmsOK() && (p.packNtc ? b.ntc==2 : b.ntc>=p.ntcs), validE=p.probes>0;
    float bmin=100,bmax=-100,emin=100,emax=-100;
    for(int i=begin;i<end && i<b.ntc && bus.bmsOK();++i){
      float v=b.temps[i];
      if(!(v>=-40 && v<=80)){validB=false;continue;}
      bmin=fminf(bmin,v);bmax=fmaxf(bmax,v);
    }
    int monitored=p.probes;
#ifdef SUNRAIL_WIRED
    if(p.ambient) --monitored;
#endif
    for(int i=0;i<monitored;++i){
      float v=probe[i].read(now);
      if(!std::isfinite(v))validE=false;
      emin=fminf(emin,v);emax=fmaxf(emax,v);
    }
    external=validE?emin:NAN;
    bool valid=(!useB || validB) && (!useE || validE);
    coldest=p.heater && valid?fminf(useB?bmin:100,useE?emin:100):NAN;
    hottest=p.heater && valid?fmaxf(useB?bmax:-100,useE?emax:-100):NAN;
    bool hot=(useB && bmax>=p.highTrip) || (useE && emax>=p.highTrip);
    if((heat && hot) || (valid && p.heater && hottest-coldest>=p.deltaTrip))trip=true;
    if(heat && now-heatChanged>=60000ULL*p.heatMinutes)trip=true;
    // Each group uses its coldest probe for demand. Every selected probe
    // must be good, even in OR mode. A hot probe always has veto power.
    bCold=validB && (bCold ? bmin<p.heatOff : bmin<=p.heatOn);
    eCold=validE && (eCold ? emin<p.heatOff : emin<=p.heatOn);
    bool want=p.heater==1?bCold:p.heater==2?eCold:p.heater==3?(bCold||eCold):(bCold&&eCold);
    bool ready=heatReady.held(valid && heaterPermit && !trip && !heatOff,now,10);
    heatReason=!p.heater?"disabled":
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
      !heatSwitch?"switch_open":
#endif
      trip?"trip":!valid?"sensor":!heaterPermit?"interlock":
      heatOff?"off":hot?"warm":!want?"satisfied":!ready || (!heat && now-heatChanged<30000)?"waiting":"heating";
    bool next=!strcmp(heatReason,"heating");
    if(next!=heat){heat=next;heatChanged=now;log("heater",heat);}
  }
  void sample(const Config &cfg,const Acquisition &bus,bool blocked,bool contact,bool scheduledOff) {
    uint64_t now=uptimeMs();
    const auto &p=cfg.plant;
    const auto &b=bus.pack;
    bool fresh=cfg.bms && bus.bmsOK() && b.series==4 && b.v>0 && b.soc<=100;
    const bool discharge=fresh && b.fets<=3 && (b.fets&2);
    const bool safe=discharge && !b.protect;
    const bool ready=discharge && b.soc>p.reserve && !blocked && !ioFault && !bus.fet.busy();
    permit=ready && !b.protect;
    // JBD 03, protection bit 5. Match the entire word, including reserved
    // bits. Only the heater may run, and only with charge OFF, discharge ON.
    chargeColdOnly=fresh && b.protect==0x0020;
    heaterPermit=permit || (ready && p.heatCold && chargeColdOnly && b.fets==2);
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
    heaterPermit=heaterPermit && heatSwitch;
#endif
    double hours=last && now-last<=2500 ? (now-last)/3600000.0 : 0;
    last=now;
    bool measured=std::isfinite(ac) && std::isfinite(dc);
    unloaded=quiet.held(measured && ac<=p.loadW && contact,now,p.quietSec);
    shedNow=p.shed && (!safe || shedding.held(b.soc<=p.reserve,now,p.shedDelay));
    bool mismatch=badFeedback.held(p.feedback && (!sensed || confirmed!=contact),now,5);
    if(p.feedback && sensed && confirmed && measured && ac<=2)idleWh+=dc*hours;
    if(p.feedback && sensed && !confirmed && scheduledOff)savedWh+=p.idleW*hours;
    if(fresh){
      if(b.a<0)usedAh-=b.a*hours;
      if(lastBasicSeen!=bus.lastBasic){
        if(!lastBasicSeen || bus.lastBasic-lastBasicSeen>6000)average=b.a;
        else {
          average+=(b.a-average)*0.1f;
          if(priorA-b.a>=5 && priorV>b.v)sag=1000*(priorV-b.v)/(priorA-b.a);
        }
        lastBasicSeen=bus.lastBasic;priorV=b.v;priorA=b.a;
      }
    } else {lastBasicSeen=0;average=NAN;}
    bool ah=fresh && b.capacity>0 && b.remaining<=b.capacity;
    etaFull=ah && average>0.25 ? (b.capacity-b.remaining)/average:NAN;
    etaEmpty=ah && average< -0.25 ? fmax(0.,b.remaining-b.capacity*p.reserve/100.)/-average:NAN;
    cellDelta=-1;
    if(fresh && bus.cellsAt && now-bus.cellsAt<6000 && b.count==4){
      int hi=0,lo=65535;
      for(int i=0;i<4;++i){if(b.mv[i]>hi)hi=b.mv[i];if(b.mv[i]<lo)lo=b.mv[i];}
      cellDelta=hi-lo;
    }
    thermal(p,bus,now);
    Flow flow;
    // Positive net charge is available for discretionary loads. Keep
    // reservations and trip handling above both Auto and Hand priority.
    float values[]={fresh?float(b.soc):NAN,bus.flowReading(flow)?b.v*b.a:NAN,external,
                    fresh?b.v:NAN,measured?ac:NAN};
    for(int i=0;i<2;++i){
      bool was=aux[i].on;
      aux[i].tick(p.rule[i],values,permit,now);
      if(was!=aux[i].on)log(i?"aux2":"aux1",aux[i].on);
    }
    uint16_t mask=0;
    if(low.held(fresh && b.soc<=p.lowAlarm+((alarms&1)?p.alarmBand:0),now,p.alarmDelay))mask|=1;
    if(spread.held(cellDelta>=p.spreadAlarm-((alarms&2)?p.spreadAlarm/10:0),now,p.alarmDelay))mask|=2;
    if(cfg.bms && !fresh && now>6000)mask|=4;
    if(fresh && b.protect)mask|=8;
    if(p.heater && !std::isfinite(coldest) && now>6000)mask|=16;
    if(trip)mask|=32;
    if(mismatch)mask|=64;
    if(shedNow)mask|=128;
    if(ioFault || (now>6000 && ((p.meters && !measured) || (p.probes && !std::isfinite(external)) ||
       (p.fram && !framOK) || (p.rtc && !rtcOK) || (p.oled && !displayOK))))mask|=256;
    if(!bus.veOK() && now>10000)mask|=512;
    if(bus.fresh(6) && bus.samples[6].value)mask|=1024;
    alarm(mask);
  }
  static void number(JsonObject o,const char *key,double x) {
    if(std::isfinite(x))o[key]=hundredths(x);else o[key]=nullptr;
  }
  void reportPlant(JsonObject o,const Config &cfg,const Acquisition &bus) const {
    const auto &p=cfg.plant;
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
    o["heat_switch"]=heatSwitch;
#ifdef SUNRAIL_WIRED
    o["probe1_id"]=romLabel[0];o["probe2_id"]=romLabel[1];
#endif
#endif
    o["heat_off"]=heatOff;
    o["io_fault"]=ioFault;
    o["heater"]=heat;o["heat_state"]=heatReason;o["trip"]=trip;
    o["alarm"]=alarms;o["unacked"]=unacked;o["first"]=first;o["seq"]=sequence;
    o["charge_cold_only"]=chargeColdOnly;o["heater_permit"]=heaterPermit;
    o["permit"]=permit;o["unloaded"]=unloaded;
    o["rtc"]=rtcOK;o["fram"]=framOK;o["oled"]=displayOK;
    for(int i=0;i<2;++i){
      auto a=o.createNestedObject(i?"aux2":"aux1");
      const auto now=uptimeMs();
      a["hand_s"]=aux[i].mode==2 && aux[i].until>now ? (aux[i].until-now+999)/1000 : 0;
      a["on"]=aux[i].on;a["mode"]=aux[i].mode;a["demand"]=aux[i].demand;
      number(o,i?"probe2_c":"probe1_c",probe[i].read(uptimeMs()));
    }
    number(o,"cold_c",coldest);number(o,"hot_c",hottest);
    number(o,"ac_w",ac);number(o,"dc_w",dc);
    number(o,"eff_pct",dc>=5 && ac<=dc ? ac*100/dc:NAN);
    number(o,"idle_wh",p.feedback && p.meters?idleWh:NAN);
    number(o,"saved_est_wh",p.feedback?savedWh:NAN);
    number(o,"to_full_h",etaFull);number(o,"to_reserve_h",etaEmpty);
    number(o,"sag_mohm",sag);number(o,"discharged_ah",usedAh);
    number(o,"equiv_cycles",p.ratedAh?usedAh/p.ratedAh:NAN);
    number(o,"capacity_pct",p.ratedAh && bus.bmsOK() && bus.pack.capacity>0 ?
        100.*bus.pack.capacity/p.ratedAh:NAN);
    if(p.feedback && sensed)o["inverter_on"]=confirmed;else o["inverter_on"]=nullptr;
  }
};
