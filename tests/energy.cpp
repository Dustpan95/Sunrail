#include "Telemetry.h"
#include "EnergyStore.h"
#include <cassert>
#include <iostream>

uint64_t local(int year,int month,int day,int hour=0) {
  struct tm t{};
  t.tm_year=year-1900; t.tm_mon=month-1; t.tm_mday=day; t.tm_hour=hour;
  t.tm_isdst=-1;
  return uint64_t(mktime(&t))*1000;
}
int main() {
  setenv("TZ",zones[0],1); tzset();
  Acquisition bus;
  EnergyStore flash;
  saved = "untouched settings";
  flash.load(bus.energy);
  assert(!bus.energy.storageError);
  clockMs = (1ULL << 32) - 5000;
  uint64_t wall = 0;
  auto sample = [&](double source, double battery, uint64_t step = 1000) {
    clockMs += step;
    wall += step;
    bus.lastBasic = clockMs;
    for (int i = 0; i < NR; i++) bus.samples[i] = {12, clockMs, 0};
    bus.samples[4].value = source;
    bus.pack.v = 12;
    bus.pack.a = battery;
    bus.meterTick(wall);
  };
  DynamicJsonDocument doc(4608);
  auto read = [&] {
    bus.totals(doc.to<JsonObject>());
    assert(!doc.overflowed());
  };
  sample(20,10);
  read();
  assert(!doc["clock_ok"] && doc["today"].isNull() && doc["load_w"]==120);
  // No broker. 240 W solar, 120 W into the pack. Cross millis rollover.
  wall = local(2026,1,31,19);
  sample(20,10,0);
  for (int i=0; i<3600; ++i) {
    sample(20,10);
    bus.meterTick(wall);
  }
  read();
  auto day = doc["today"].as<JsonObject>();
  assert(day["metered_s"]==3600 && day["dc_wh"]==120);
  assert(day["solar_direct_wh"]==120 && day["solar_bus_wh"]==240);
  assert(day["solar_self_pct"]==50 && day["ac_est_wh"]==108);
  assert(doc["ac_est_w"]==108 && doc["inverter_eff_pct"]==90);
  assert(doc["last_60m"]["dc_wh"]==120 && doc["yesterday"].isNull());
  // An abrupt load change, then a half-minute edge in the rolling window.
  bus.energy.pause();
  sample(0,-20,0);
  for (int i=0;i<1830;++i) sample(0,-20);
  read();
  assert(doc["last_60m"]["dc_wh"]==181 && doc["last_60m"]["metered_s"]==3600);
  bus.lastBasic -= 2500;
  bus.meterTick(wall);
  read();
  assert(!doc.containsKey("load_w") && !doc["recording"] && doc["today"]["dc_wh"]==242);
  sample(10,-5,3600000);
  read();
  assert(doc["last_60m"].isNull() && doc["today"]["metered_s"]==5430);
  assert(doc["dc_load_w"]==180 && doc["solar_direct_w"]==120);
  sample(10,-5,4000);
  read();
  assert(doc["today"]["metered_s"]==5430);
  flash.save(bus.energy,899999);
  assert(!writes);
  flash.save(bus.energy,900000);
  assert(writes==1 && !bus.energy.dirty && saved=="untouched settings");
  bus.energy = Energy{};
  flash.load(bus.energy);
  read();
  assert(!doc["clock_ok"] && doc["today"].isNull());
  bus.energy.efficiency = 80;
  sample(0,-10);
  for (int i=0; i<3600; ++i) sample(0,-10);
  Telemetry tx;
  bool published = false;
  tx.tick(bus,1,300,true,[](JsonObject){},[&](const char *path, JsonDocument &d) {
    Message msg;
    assert(msg.prepare(path,d,1));
    if (!strcmp(path,"energy")) {
      published = true;
      assert(!deserializeJson(doc,static_cast<const char *>(msg.data)));
      assert(doc["load_ok"]==true && doc["inverter_eff_pct"]==80);
      assert(doc["solar_direct_w"]==0 && doc["ac_est_w"]==96 && doc["dc_load_w"]==120);
      assert(doc["today"]["dc_wh"]==362 && doc["today"]["ac_est_wh"]==313.8);
      assert(doc["week"]["solar_self_pct"]==50 && doc["month"]["metered_s"]==9030);
      assert(doc["last_60m"]["solar_self_pct"].isNull());
    }
    return true;
  });
  assert(published);
  failCommit=true;
  flash.save(bus.energy,901000,true);
  assert(bus.energy.storageError && bus.energy.dirty);
  failCommit=false;
  flash.save(bus.energy,902000,true);
  assert(!bus.energy.storageError && !handles);
  // Sunday, first of the month. Split a two-second interval at midnight.
  wall = local(2026,2,1)-1001;
  sample(0,-10,1);
  sample(0,-10,2000);
  read();
  assert(doc["yesterday"]["dc_wh"]==362.03);
  for (auto k : {"today","month","week"}) assert(doc[k]["metered_s"]==1);
  assert(doc["last_60m"]["metered_s"]==2);
  sample(1,2);
  read();
  assert(doc["load_w"]==-12 && doc["dc_load_w"]==0 && doc["ac_est_w"]==0);
  assert(doc["solar_direct_w"]==0 && doc["today"]["solar_self_pct"]==0);
  sample(0,-2,3*86400000ULL);
  read();
  assert(doc["today"].isNull() && doc["yesterday"].isNull() && doc["last_60m"].isNull());
  assert(!doc["month"].isNull());
  wall -= 7200000;
  sample(0,-2);
  read();
  assert(!doc["clock_ok"]);
  blob="bad";
  flash.load(bus.energy);
  assert(bus.energy.storageError && saved=="untouched settings" && !handles);

  // Both DST Sundays. Monday weeks include Sunday until Monday midnight.
  for (int month : {3,11}) {
    Energy e;
    e.totals.sunday=0;
    int dayNumber = month == 3 ? 8 : 1;
    uint64_t start = local(2026,month,dayNumber);
    uint64_t finish = local(2026,month,dayNumber+1);
    Flow load{100,50};
    for (uint64_t t=start; t<=finish; t+=2000)
      e.sample(t,t,t,&load);
    assert(e.totals.yesterday.ms == (month==3 ? 23 : 25)*3600000ULL);
    assert(!e.totals.today.ms && !e.totals.week.ms && e.totals.sane());
    assert(e.totals.rolling(finish).ms==3600000);
  }
  std::cout << "Rolling, Sunday/month, DST, offline energy, MQTT, NVS and clock guards passed. Ledger "
            << sizeof(Ledger) << " bytes.\n";
}
