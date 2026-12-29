#include "Config.h"
#include <cassert>
#include <iostream>
int main() {
  Config c;
  missingSpace = true;
  assert(!c.load(true) && writes == 0);
  assert(c.load() && writes == 1);
  missingSpace = false;
  assert(strlen(c.apKey) >= 12 && strlen(c.admin) >= 12);
  DynamicJsonDocument d(12288);
  c.write(d.to<JsonObject>());
  for (auto k : {"secret", "admin", "wifiKey", "apKey"})
    assert(!d.containsKey(k));
  // Round-trip the browser payload. ArduinoJson can borrow pointers from
  // Config::write, so reading the same document into c would alias its fields.
  String response;
  serializeJson(d, response);
  assert(!deserializeJson(d, response));
  auto ok = [&]() {
    Config t = c;
    return t.read(d.as<JsonObject>());
  };
  assert(ok());
  assert(!c.schedule && c.limitCap==0 && c.offMinute==60 && c.onMinute==240);
  d["schedule"]=true; assert(!ok());
  d["relayMode"]=1;
  d["ssid"]="example";
  d["limitCap"]=20;
  Config armed = c;
  assert(armed.read(d.as<JsonObject>()) && armed.outputsChanged(c));
  d["ntp"]="local.example";
  Config scheduleChange=armed;
  assert(scheduleChange.read(d.as<JsonObject>()) && scheduleChange.outputsChanged(armed));
  for (auto key:{"offMinute","onMinute","limitCap","restartSoc"}) {
    int originalValue=d[key];
    for(int v:{-1,1440}) { d[key]=v; assert(!ok()); }
    d[key]="15"; assert(!ok()); d[key]=originalValue;
  }
  d["onMinute"]=60; assert(!ok()); d["onMinute"]=240;
  d["relayMode"]=2; assert(!ok()); d["relayMode"]=1;
  d["limitCap"]=31; assert(!ok()); d["limitCap"]=30;
  d["restartSoc"]=0; assert(!ok()); d["restartSoc"]=100;
  d["bms"]=false; assert(!ok()); d["bms"]=true; assert(ok());
  assert(!deserializeJson(d,response));
  for(auto k:{"schedule","offMinute","onMinute","restartSoc","limitCap"}) d.remove(k);
  assert(ok());
  assert(d["inverterEfficiency"] == 90);
  d.remove("inverterEfficiency");
  Config legacy = c;
  assert(legacy.read(d.as<JsonObject>()) && legacy.inverterEfficiency == 90);
  for (int x : {-1, 0, 101}) { d["inverterEfficiency"] = x; assert(!ok()); }
  d["inverterEfficiency"] = 80.5; assert(!ok());
  d["inverterEfficiency"] = "90"; assert(!ok());
  d["inverterEfficiency"] = true; assert(!ok());
  d["inverterEfficiency"] = 1; assert(ok());
  d["inverterEfficiency"] = 100; assert(ok());
  d["inverterEfficiency"] = 87;
  assert(d["sunday"]==true && d["timeZone"]==0 && d["ntp"]=="pool.ntp.org");
  for (auto s : {"","a b","https://bad","bad:123","no..host"}) {
    d["ntp"]=s;
    assert(!ok());
  }
  d["ntp"]="192.0.2.1"; assert(ok());
  d["ntp"]="time.example";
  d["timeZone"]=zoneCount; assert(!ok());
  d["timeZone"]=7;
  d["sunday"]="true"; assert(!ok());
  d["sunday"]=false;
  assert(ok());
  for (int x : {0, 1, 3, 6, 7, 8, 9, 10, 11, 12, 17, 26, 27, 34, 99}) {
    d["vrx"] = x;
    assert(!ok());
  }
  d["vrx"] = 32;
  d["port"] = 65536;
  assert(!ok());
  d["port"] = 1883;
  for (auto t : {"", "solar/#", "solar+", "/foo", "a/", "a b"}) {
    d["topic"] = t;
    assert(!ok());
  }
  d["topic"] = "shed/power";
  for (auto k : {"secret", "admin", "wifiKey", "apKey"})
    d[k] = "example-value-test";
  d["ssid"] = "my simulation";
  d["period"] = 1;
  d["bms"] = false;
  assert(c.read(d.as<JsonObject>()) && c.store());
  Config reboot;
  assert(reboot.load(true) && writes == 2);
  assert(reboot.inverterEfficiency == 87 && reboot.timeZone==7 && !reboot.sunday && String(reboot.ntp)=="time.example");
  assert(!reboot.bms && reboot.vrx == 32 && reboot.period == 1 &&
         String(reboot.topic) == "shed/power");
  assert(String(reboot.admin) == "example-value-test" &&
         String(reboot.apKey) == reboot.admin);
  d["secret"] = "";
  d["wifiKey"] = "";
  assert(reboot.read(d.as<JsonObject>()) && *reboot.secret && *reboot.wifiKey);
  d["clearWifi"] = true;
  d["clearSecret"] = true;
  assert(reboot.read(d.as<JsonObject>()) && !*reboot.secret &&
         !*reboot.wifiKey);
  assert(reboot.destinationOK(c, d.as<JsonObject>()));
  d["clearWifi"] = "false";
  assert(!ok());
  d["clearWifi"] = false;
  d["clearSecret"] = false;
  d["ssid"] = "Other SSID";
  Config changed = c;
  assert(changed.read(d.as<JsonObject>()));
  assert(!changed.destinationOK(c, d.as<JsonObject>()));
  d["clearWifi"] = true;
  assert(changed.read(d.as<JsonObject>()) &&
         changed.destinationOK(c, d.as<JsonObject>()));
  d["host"] = "example.invalid";
  assert(changed.read(d.as<JsonObject>()) &&
         !changed.destinationOK(c, d.as<JsonObject>()));
  d["secret"] = "mock-replacement";
  assert(changed.read(d.as<JsonObject>()) &&
         changed.destinationOK(c, d.as<JsonObject>()));

  String original = saved;
  auto before = writes;
  for (const String &broken : {String("{}"), String("{broken"), String(2100, 'x')}) {
    saved = broken;
    assert(!reboot.load() && saved == broken && writes == before);
  }
  saved = original;
  for (bool *fault : {&failOpen, &failRead}) {
    *fault = true;
    assert(!reboot.load() && writes == before && saved == original);
    *fault = false;
  }
  for (bool *fault : {&failSet, &failCommit}) {
    String key = c.admin, network = c.apKey;
    *fault = true;
    assert(!c.resetKey() && key == c.admin && network == c.apKey);
    assert(original == saved);
    *fault = false;
  }
  assert(!deserializeJson(d, original));
  d.remove("apKey");
  saved.clear();
  serializeJson(d, saved);
  before = writes;
  assert(!reboot.load(true) && writes == before);
  assert(reboot.load() && *reboot.apKey && writes == before + 1);
  assert(!strcmp(c.admin, reboot.admin) && !strcmp(c.ssid, reboot.ssid));
  Config cfg;
  assert(cfg.load() && !cfg.remote && !cfg.bmsWrite && !cfg.relayMode);
  cfg.write(d.to<JsonObject>());
  for (auto k : {"remote","veWrite","bmsWrite","relayWrite","relayLow","relayPin","relayMode","pulseMs","keySet"})
    d.remove(k);
  Config migration = cfg;
  assert(migration.read(d.as<JsonObject>()) && !migration.remote && !migration.relayMode);
  assert(!migration.outputsChanged(cfg));
  d["relayMode"]=2;
  d["relayPin"]=cfg.vrx;
  assert(!ok());
  d["relayPin"]=34;
  assert(!ok());
  d["relayPin"]=25;
  for(int duration:{0,99,5001}) { d["pulseMs"]=duration; assert(!ok()); }
  d["pulseMs"]=500;
  d["remote"]="true"; assert(!ok());
  d["remote"]=true; assert(!ok());
  d["host"]="example.invalid";
  d["commandKey"]=String(32,'v');
  d["relayLow"]=true;
  d["relayWrite"]=true;
  assert(migration.read(d.as<JsonObject>()) && migration.outputsChanged(cfg));
  assert(migration.store() && cfg.load(true) && cfg.remote && cfg.relayWrite && cfg.relayLow);
  cfg.write(d.to<JsonObject>());
  assert(!d.containsKey("commandKey") && d["keySet"]==true);
  String exported; serializeJson(d,exported); assert(!deserializeJson(d,exported));
  d["commandKey"]="";
  assert(cfg.read(d.as<JsonObject>()) && strlen(cfg.commandKey)==32);
  d["clearKey"]=true;
  Config tmp=cfg;
  assert(!tmp.read(d.as<JsonObject>()));
  d["remote"]=false;
  assert(cfg.read(d.as<JsonObject>()) && !*cfg.commandKey);
  Config full;
  // Worst-case escaping for fields that permit quotes or backslashes.
  auto fill = [](auto &s, char value) {
    memset(s, value, sizeof(s) - 1);
    s[sizeof(s) - 1] = 0;
  };
  fill(full.ntp, 'x');
  fill(full.ssid, '"');
  fill(full.wifiKey, '"');
  fill(full.commandKey, 'x');
  fill(full.admin, '"');
  fill(full.apKey, '"');
  fill(full.secret, '"');
  fill(full.name, '"');
  fill(full.host, 'b');
  fill(full.user, '"');
  fill(full.topic, '"');
  assert(full.store() && saved.size() <= 2048);
  String encoded = saved;
  assert(reboot.load(true) && reboot.store() && saved == encoded);
  full.plant.probes=2;full.plant.heater=4;full.plant.heatCold=1;full.plant.rtc=full.plant.oled=full.plant.fram=1;
  full.plant.rule[0].first=full.plant.rule[1].first=3;
  full.plant.meters=full.plant.modbus=full.plant.tls=1;
  assert(full.store() && saved.size()<=3800 && reboot.load(true) && reboot.plant.same(full.plant));
  std::cout<<"Extended settings fixture "<<saved.size()<<" bytes.\n";
  assert(!handles);
  std::cout << "Full-length settings round trip: " << encoded.size()
            << " encoded bytes.\n";
  std::cout << "NVS error handling, migration and destination changes passed.\n";
  std::cout << "Configuration validation, password redaction and mock flash "
               "persistence passed.\n";
}
