#pragma once
#include <ArduinoJson.h>

// Integer fields carry their defaults and bounds together. 0 disables optional I/O.
#ifdef SUNRAIL_WIRED
#define PROBE_FIELDS(X) X(ambient,0,0,1)
#else
#define PROBE_FIELDS(X)
#endif
#define PLANT_FIELDS(X) PROBE_FIELDS(X) \
 X(heater,0,0,4) X(heatCold,0,0,1) X(probes,0,0,2) X(ntcs,2,1,16) X(packNtc,0,0,2) X(heatOn,4,-25,18) \
 X(heatOff,9,-24,20) X(highTrip,18,1,30) X(deltaTrip,10,1,25) \
 X(heatMinutes,30,1,120) X(reserve,25,1,95) X(shed,0,0,1) \
 X(shedDelay,30,1,600) X(feedback,0,0,1) X(idleW,10,0,100) \
 X(loadGuard,0,0,1) X(loadW,20,1,500) X(quietSec,600,5,3600) \
 X(meters,0,0,1) X(acScale,2500,50,10000) X(dcScale,3000,50,10000) \
 X(ratedAh,0,0,5000) X(lowAlarm,20,1,99) X(spreadAlarm,80,5,1000) \
 X(alarmDelay,10,0,600) X(alarmBand,3,1,15) X(handSec,60,5,600) \
 X(rtc,0,0,1) X(oled,0,0,1) X(fram,0,0,1) X(tls,0,0,1) \
 X(modbus,0,0,1) X(ackRegister,0,0,1) X(auxRemote,0,0,1)
#define RULE_FIELDS(X) \
 X(first,0,0,10) X(level,0,-10000,10000) X(second,0,0,10) \
 X(other,0,-10000,10000) X(either,0,0,1) X(band,1,0,500) \
 X(onDelay,10,0,3600) X(offDelay,2,0,3600) X(minRun,10,0,3600) X(minRest,30,0,3600)
#define DECLARE(k,d,l,h) int k=d;
#define SAVE(k,d,l,h) o[#k]=k;
#define READ(k,d,l,h) if(o.containsKey(#k)){ if(!o[#k].is<int>())return false; k=o[#k]; if(k<l || k>h)return false; }
#define EQUAL(k,d,l,h) if(k!=old.k)return false;

struct OutputRule {
  RULE_FIELDS(DECLARE)
  char label[25]={};
  void write(JsonObject o) const {
    RULE_FIELDS(SAVE)
    // A temporary migration rule may expire before this document is read.
    o["label"]=JsonString(label,JsonString::Copied);
  }
  bool read(JsonObject o) {
    RULE_FIELDS(READ)
    if(o.containsKey("label")){
      if(!o["label"].is<const char*>())return false;
      auto v=o["label"].as<JsonString>();
      if(v.size()>24 || strlen(v.c_str())!=v.size())return false;
      for(const char* c=v.c_str();*c;++c)if(uint8_t(*c)<32)return false;
      memmove(label,v.c_str(),v.size()+1);
    }
    return !second || first;
  }
  bool same(const OutputRule &old) const { RULE_FIELDS(EQUAL) return !strcmp(label,old.label); }
};
struct PlantConfig {
  PLANT_FIELDS(DECLARE)
  OutputRule rule[2];
  bool i2c() const { return rtc || oled || fram; }
  bool outputs() const { return heater || rule[0].first || rule[1].first; }
  bool reserved(int pin) const {
#ifdef SUNRAIL_FULL
    if(heater && pin==13) return true;
#endif
    return (heater && pin==32) || (rule[0].first && pin==33) ||
           (rule[1].first && pin==23) || (probes && pin==18) ||
           (probes==2 && pin==19) || (i2c() && (pin==21 || pin==22));
  }
  void write(JsonObject o) const {
    PLANT_FIELDS(SAVE)
    rule[0].write(o.createNestedObject("a"));
    rule[1].write(o.createNestedObject("b"));
  }
  bool read(JsonObject o) {
    PLANT_FIELDS(READ)
    int i=0;
    for (auto key : {"a","b"}) {
      if(o.containsKey(key) && (!o[key].is<JsonObject>() || !rule[i].read(o[key]))) return false;
      for(int test:{rule[i].first,rule[i].second}) {
        if((test==5 || test==6) && !probes)return false;
        if((test==9 || test==10) && !meters)return false;
      }
      ++i;
    }
#ifdef SUNRAIL_WIRED
    if(ambient && probes!=2)return false;
#endif
    return heatOn<heatOff && heatOff<highTrip && (heater<2 || probes) &&
           (!ackRegister || modbus) && (!loadGuard || meters);
  }
  bool same(const PlantConfig &old) const {
    PLANT_FIELDS(EQUAL)
    return rule[0].same(old.rule[0]) && rule[1].same(old.rule[1]);
  }
};
#undef DECLARE
#undef SAVE
#undef READ
#undef EQUAL
#undef RULE_FIELDS
#undef PLANT_FIELDS
#undef PROBE_FIELDS
