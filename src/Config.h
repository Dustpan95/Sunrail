#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <nvs.h>
#include "Energy.h"
#include "BuildProfile.h"
#include "PlantConfig.h"
#include "StationIPv4.h"
#include <memory>
#include <new>
// Keep the USB and UART0 consoles separate from the VE.Direct port.
// Prefer native USB when the host opens it. Never echo a password on both.
#if defined(SUNRAIL_C6) && defined(ARDUINO_ARCH_ESP32)
inline Stream &localConsole() {
  if (Serial || Serial.available()) return Serial;
  return Serial0;
}
#else
inline decltype(Serial) &localConsole() { return Serial; }
#endif
#include "IntegrationConfig.h"
#ifdef SUNRAIL_MESH
#include "heltec/MeshPolicy.h"
#endif
struct Config : integrations::Options {
  PlantConfig plant;
  bool opcMonitor=false;
#ifdef SUNRAIL_MESH
  bool meshEnabled=false;
  int meshSlot=0;
  char meshKey[65]={};
  bool meshChannel(air::Channel &out)const{
    char line[84];
    snprintf(line,sizeof line,"MESH-US %d %s",meshSlot,meshKey);
    return out.parse(line);
  }
  bool readMesh(JsonObject o,bool loading){
    for(auto k:{"meshEnabled","meshConfirm","forgetMeshKey"})
      if(o.containsKey(k)&&!o[k].is<bool>())return false;
    if(o.containsKey("meshSlot")&&!o["meshSlot"].is<int>())return false;
    int slot=o["meshSlot"]|meshSlot;
    bool enable=o["meshEnabled"]|meshEnabled;
    char key[65]={};
    if(slot<0||slot>104||!text(o,"meshKey",key))return false;
    bool forget=o["forgetMeshKey"]==true;
    if(forget&&(enable||*key))return false;
    if(enable&&!loading&&(!meshEnabled||slot!=meshSlot||*key)&&o["meshConfirm"]!=true)return false;
    if(forget)meshKey[0]=0;
    if(*key)memcpy(meshKey,key,sizeof key);
    meshSlot=slot;meshEnabled=enable;
    air::Channel ch;
    return (!meshEnabled&&!*meshKey)||meshChannel(ch);
  }
#endif
  sunrail::StationIPv4 lan;
  char name[33] = "Solar station", ssid[33] = "", wifiKey[64] = "",
       host[81] = "", user[65] = "", secret[97] = "", topic[81] = "solar",
       admin[65] = "", apKey[64] = "";
  int port = 1883, period = 5;
#ifdef SUNRAIL_WIRED
  int vrx=4, vtx=5, brx=6, btx=7;
  Config(){ plant.oled=1; relayPin=47; relayLow=true; }
#elif defined(SUNRAIL_HELTEC)
  int vrx = 4, vtx = 5, brx = -1, btx = -1;
  char bleMac[18] = {};
  int bleType = 0;
  bool inputs = false;
  Config() { bms=false; plant.oled=1; }
  static bool validMac(const char *m) {
    if(strlen(m)!=17 || !strcmp(m,"00:00:00:00:00:00") || !strcasecmp(m,"ff:ff:ff:ff:ff:ff")) return false;
    for(unsigned i=0;i<17;++i)
      if(i%3==2 ? m[i]!=':' : !isxdigit((unsigned char)m[i])) return false;
    return true;
  }
#elif defined(SUNRAIL_C6)
  int vrx=18, vtx=19, brx=-1, btx=-1;
  bool veDuplex=false;
#else
  int vrx = 16, vtx = 17, brx = 26, btx = 27;
#endif
#ifdef SUNRAIL_VICTRON
  Config() {
#ifdef SUNRAIL_C6
    relayPin=-1;
#endif
    bms=false;
    strlcpy(name,"Sunrail - Victron",sizeof name);
    strlcpy(topic,"sunrail-bench",sizeof topic);
  }
#endif
  bool bms = true, remote = false, veWrite = false, bmsWrite = false;
  bool relayWrite = false, relayLow = false;
  int inverterEfficiency = 90, timeZone = 0;
  bool sunday = true, schedule = false;
  int offMinute = 60, onMinute = 240, restartSoc = 25, limitCap = 0;
  char ntp[128] = "pool.ntp.org";
  int relayPin = 25, relayMode = 0, pulseMs = 500;
  char commandKey[65] = {};
  bool outputsChanged(const Config &old) const {
    // A gateway or resolver change can redirect an enabled broker connection.
#ifdef SUNRAIL_MESH
    if(meshEnabled!=old.meshEnabled||meshSlot!=old.meshSlot||strcmp(meshKey,old.meshKey))return true;
#endif
    return opcMonitor!=old.opcMonitor || haDiscovery!=old.haDiscovery || radios() || old.radios() ||
      ((remote || plant.tls || schedule || plant.outputs() || plant.modbus) && !lan.same(old.lan)) ||
      !plant.same(old.plant) ||
      ((plant.outputs() || plant.modbus || plant.tls || plant.shed || plant.feedback) &&
       (bms!=old.bms || brx!=old.brx || btx!=old.btx || vrx!=old.vrx || vtx!=old.vtx ||
        strcmp(ssid,old.ssid) || strcmp(host,old.host) || port!=old.port)) ||
      (schedule && (!old.schedule || offMinute!=old.offMinute ||
          onMinute!=old.onMinute || restartSoc!=old.restartSoc ||
          timeZone!=old.timeZone || strcmp(ntp,old.ntp) || bms!=old.bms ||
          brx!=old.brx || btx!=old.btx || strcmp(ssid,old.ssid))) ||
      (limitCap && (limitCap!=old.limitCap || bms!=old.bms ||
          vrx!=old.vrx || vtx!=old.vtx || brx!=old.brx || btx!=old.btx)) ||
      (remote && !old.remote) || (veWrite && !old.veWrite) ||
      (bmsWrite && !old.bmsWrite) || (relayWrite && !old.relayWrite) ||
      strcmp(commandKey, old.commandKey) ||
      (relayMode && (relayMode!=old.relayMode || relayPin!=old.relayPin ||
                     relayLow!=old.relayLow || pulseMs!=old.pulseMs)) ||
      ((remote || bmsWrite) && (strcmp(host,old.host) || port!=old.port ||
          strcmp(topic,old.topic) || strcmp(user,old.user) || bms!=old.bms ||
          vrx!=old.vrx || vtx!=old.vtx || brx!=old.brx || btx!=old.btx));
  }
  void write(JsonObject o, bool privateFields = false) const {
    writeOptions(o,privateFields);
    if(!privateFields||opcMonitor)o["opcMonitor"]=opcMonitor;
#ifdef SUNRAIL_MESH
    if(!privateFields||meshEnabled||meshSlot||*meshKey){
      o["meshEnabled"]=meshEnabled;o["meshSlot"]=meshSlot;
      if(privateFields)o["meshKey"]=meshKey;
      else {o["meshKeySet"]=bool(*meshKey);o["meshBuild"]="sunrail-sx1262-v1";}
    }
#endif
    if (!privateFields || !plant.same(PlantConfig{}))
      plant.write(o.createNestedObject("plant"));
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_VICTRON)
    // Preserve RC8 rollback compatibility on boards gaining Modbus in RC9.
    if(privateFields&&plant.modbus){
      o["mbRead"]=true;o["mbAck"]=bool(plant.ackRegister);
      o["plant"]["modbus"]=0;o["plant"]["ackRegister"]=0;
    }
#endif
    if(!privateFields) o["profile"]=sunrail::Profile;
    o["name"] = name;
    o["ssid"] = ssid;
    if (!privateFields || lan.fixed()) lan.write(o);
    o["host"] = host;
    o["user"] = user;
    o["topic"] = topic;
    o["port"] = port;
    o["period"] = period;
    o["inverterEfficiency"] = inverterEfficiency;
    o["ntp"] = ntp;
    o["timeZone"] = timeZone;
    o["sunday"] = sunday;
    o["schedule"] = schedule;
    o["offMinute"] = offMinute;
    o["onMinute"] = onMinute;
    o["restartSoc"] = restartSoc;
#ifdef SUNRAIL_VICTRON
    // Older solo builds require limitCap == 0 in their NVS record.
    if(privateFields){o["soloCap"]=limitCap;o["limitCap"]=0;}
    else o["limitCap"]=limitCap;
#else
    o["limitCap"] = limitCap;
#endif
#ifdef SUNRAIL_C6
    o["veDuplex"]=veDuplex;
#endif
    o["vrx"] = vrx;
    o["vtx"] = vtx;
    o["brx"] = brx;
    o["btx"] = btx;
    o["bms"] = bms;
#ifdef SUNRAIL_WIRED
    o["heltec"]=true;
    o["wired"]=true;
#elif defined(SUNRAIL_HELTEC)
    o["heltec"] = true;
    o["bleMac"] = bleMac;
    o["bleType"] = bleType;
    o["inputs"] = inputs;
#endif
    o["remote"] = remote;
    o["veWrite"] = veWrite;
    o["bmsWrite"] = bmsWrite;
    o["relayWrite"] = relayWrite;
    o["relayLow"] = relayLow;
    o["relayPin"] = relayPin;
    o["relayMode"] = relayMode;
    o["pulseMs"] = pulseMs;
    if (!privateFields) o["keySet"] = bool(*commandKey);
    if (privateFields) {
      o["commandKey"] = commandKey;
      o["apKey"] = apKey;
      o["admin"] = admin;
      o["secret"] = secret;
      o["wifiKey"] = wifiKey;
    }
  }
  template <size_t N>
  bool field(JsonObject o, const char *key, char (&out)[N],
             bool password = false) {
    if (!o.containsKey(key))
      return true;
    if (!o[key].is<const char *>())
      return false;
    const char *s = o[key];
    if (strlen(s) >= N)
      return false;
    for (auto p = s; *p; p++)
      if (uint8_t(*p) < 32)
        return false;
    if (*s || !password)
      memmove(out, s, strlen(s) + 1);
    return true;
  }
  bool read(JsonObject o, const char **networkError=nullptr,bool loading=false) {
    auto error=lan.read(o);
    if (networkError) *networkError=error;
    if (error) return false;
    if (o.containsKey("profile") && (!o["profile"].is<const char *>() ||
        strcmp(o["profile"].as<const char *>(), sunrail::Profile))) return false;
    if (!field(o, "name", name) || !field(o, "ssid", ssid) ||
        !field(o, "host", host) || !field(o, "user", user) ||
        !field(o, "topic", topic) || !field(o, "wifiKey", wifiKey, true) ||
        !field(o, "apKey", apKey, true) || !field(o, "admin", admin, true) ||
        !field(o, "secret", secret, true))
      return false;
#ifdef SUNRAIL_MESH
    if(!readMesh(o,loading)){
      if(networkError)*networkError="Check Meshtastic slot, key and antenna confirmation.";
      return false;
    }
#else
    if(o.containsKey("meshEnabled")||o.containsKey("meshKey")||o.containsKey("meshSlot"))return false;
#endif
    if(o.containsKey("opcMonitor")&&!o["opcMonitor"].is<bool>())return false;
    opcMonitor=o["opcMonitor"]|opcMonitor;
    if(opcMonitor&&!*host)return false;
    if(!readOptions(o,loading,host)){
      if(networkError)*networkError="Check integration mode, broker, BLE addresses and Instant Readout key.";
      return false;
    }
    if (lan.fixed() && !*ssid) {
      if (networkError) *networkError="Set a Wi-Fi SSID for Static IPv4.";
      return false;
    }
    for (auto k : {"clearSecret", "clearWifi"})
      if (o.containsKey(k) && !o[k].is<bool>())
        return false;
    if (o["clearSecret"] == true)
      secret[0] = 0;
    if (o["clearWifi"] == true)
      wifiKey[0] = 0;
    if (!o["bms"].is<bool>())
      return false;
    port = o["port"] | 0;
    period = o["period"] | 0;
    if (!field(o, "ntp", ntp) || !*ntp || strspn(ntp,
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-") != strlen(ntp) ||
        *ntp == '.' || strstr(ntp, "..")) return false;
    if (o.containsKey("timeZone") && !o["timeZone"].is<int>()) return false;
    timeZone = o["timeZone"] | timeZone;
    if (timeZone < 0 || timeZone >= zoneCount) return false;
    if (o.containsKey("sunday") && !o["sunday"].is<bool>()) return false;
    sunday = o["sunday"] | sunday;
    if (o.containsKey("inverterEfficiency")) {
      if (!o["inverterEfficiency"].is<int>()) return false;
      inverterEfficiency = o["inverterEfficiency"];
      if (inverterEfficiency < 1 || inverterEfficiency > 100) return false;
    }
    vrx = o["vrx"] | -1;
    vtx = o["vtx"] | -1;
    brx = o["brx"] | -1;
    btx = o["btx"] | -1;
    bms = o["bms"] | false;
    if (!field(o, "commandKey", commandKey, true)) return false;
    for (auto key : {"schedule","remote","veWrite","bmsWrite","relayWrite","relayLow","clearKey"})
      if (o.containsKey(key) && !o[key].is<bool>()) return false;
    for (auto key : {"relayMode","relayPin","pulseMs","offMinute","onMinute","restartSoc","limitCap"})
      if (o.containsKey(key) && !o[key].is<int>()) return false;
    if (o["clearKey"] == true) commandKey[0]=0;
    remote = o["remote"] | remote;
    veWrite = o["veWrite"] | veWrite;
    bmsWrite = o["bmsWrite"] | bmsWrite;
    relayWrite = o["relayWrite"] | relayWrite;
    relayLow = o["relayLow"] | relayLow;
    relayMode = o["relayMode"] | relayMode;
    relayPin = o["relayPin"] | relayPin;
    pulseMs = o["pulseMs"] | pulseMs;
    schedule = o["schedule"] | schedule;
    offMinute = o["offMinute"] | offMinute;
    onMinute = o["onMinute"] | onMinute;
    restartSoc = o["restartSoc"] | restartSoc;
    limitCap = o["limitCap"] | limitCap;
    if (offMinute<0 || offMinute>=1440 || onMinute<0 || onMinute>=1440 ||
        offMinute==onMinute || restartSoc<1 || restartSoc>100 ||
        limitCap<0 || limitCap>30 ||
#ifndef SUNRAIL_VICTRON
        (limitCap && !bms) ||
#endif
        (schedule && (relayMode!=1 || !bms || !*ssid))) return false;
    if (relayMode<0 || relayMode>2 || pulseMs<100 || pulseMs>5000 ||
        (remote && (!*host || strlen(commandKey)<32)) ||
        (bmsWrite && !bms) || (relayWrite && !relayMode) ||
        (*commandKey && strlen(commandKey)<32)) return false;
    for (auto k=commandKey; *k; ++k)
      if (*k < 33 || *k > 126) return false;
    if(o.containsKey("plant") && (!o["plant"].is<JsonObject>() || !plant.read(o["plant"]))) return false;
    if(((plant.outputs() || plant.shed) && !bms) ||
       ((plant.feedback || plant.shed) && relayMode!=1) ||
       (plant.loadGuard && !schedule) ||
       (plant.shed && schedule && restartSoc<=plant.reserve) ||
       (plant.auxRemote && !remote) || (plant.tls && !*host))return false;
#ifdef SUNRAIL_WIRED
    if (vrx!=4 || vtx!=5 || brx!=6 || btx!=7 || relayPin!=47 || !relayLow ||
        plant.feedback || plant.meters ||
        plant.rtc || plant.fram ||
        o.containsKey("inputs") || o.containsKey("bleMac")) return false;
#elif defined(SUNRAIL_HELTEC)
    // This board has no equipment write path and no wired BMS connector.
    if (!field(o,"bleMac",bleMac) || !o["bleType"].is<int>()) return false;
    bleType = o["bleType"];
    if(o.containsKey("inputs") && !o["inputs"].is<bool>())return false;
    inputs = o["inputs"] | inputs;
    if ((bleType!=0 && bleType!=1) || ((bms || *bleMac) && !validMac(bleMac)) ||
        vrx!=4 || vtx!=5 || brx!=-1 || btx!=-1 || remote || relayMode || schedule ||
        relayWrite || bmsWrite || veWrite || limitCap || *commandKey ||
        plant.outputs() || plant.feedback || plant.probes || plant.meters ||
        plant.modbus || plant.rtc || plant.fram || plant.shed) return false;
#else
#ifdef SUNRAIL_VICTRON
    if (bms || bmsWrite || relayWrite || relayMode || schedule ||
        plant.outputs() || plant.i2c() || plant.shed || plant.feedback || plant.meters ||
        plant.probes || plant.ackRegister || plant.auxRemote) return false;
#endif
#ifdef SUNRAIL_C6
    if(o.containsKey("veDuplex")) {
      if(!o["veDuplex"].is<bool>()) return false;
      veDuplex=o["veDuplex"].as<bool>();
    }
    if(!veDuplex) veWrite=false;
    // These six header pins avoid flash, USB, UART0, BOOT and JTAG.
    if (!o["vrx"].is<int>() || !o["vtx"].is<int>() ||
        vrx<18 || vrx>23 || vtx<18 || vtx>23 || vrx==vtx ||
        brx!=-1 || btx!=-1 || relayPin!=-1 || relayLow) return false;
#else
    int pins[] = {vrx, vtx, brx, btx, relayPin};
    for (int i = 0; i < 5; i++) {
      bool safe = false;
      for (int x : {13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33})
        if (pins[i] == x)
          safe = true;
      if (!safe)
        return false;
      if (i==4 && !relayMode) continue;
      if (plant.reserved(pins[i])) return false;
      for (int j = 0; j < i; j++)
        if (pins[i] == pins[j])
          return false;
    }
#endif
#endif
    return *name && *topic && *topic != '/' &&
           topic[strlen(topic) - 1] != '/' && !strpbrk(topic, "+# ") &&
           !strpbrk(host, " /:") && port > 0 && port < 65536 && period >= 1 &&
           period <= 300 && strlen(admin) >= 12 &&
           (!*apKey || strlen(apKey) >= 12) &&
           (!*wifiKey || strlen(wifiKey) >= 8);
  }
  // A blank edit keeps the stored password only for the same destination.
  bool destinationOK(const Config &before, JsonObject edit) const {
    return (!strcmp(before.ssid, ssid) || !*before.wifiKey || !*wifiKey ||
            strlen(edit["wifiKey"] | "")) &&
           ((!strcmp(before.host, host) && before.port == port) || !*host ||
            !*before.secret || !*secret || strlen(edit["secret"] | ""));
  }
  static const char *storageKey() {
#ifdef SUNRAIL_WIRED
    return "v3wired";
#elif defined(SUNRAIL_C6)
    return "c6ve";
#elif defined(SUNRAIL_VICTRON)
    return "veonly";
#else
    return "config";
#endif
  }
  bool store() const {
    DynamicJsonDocument doc(8192);
    write(doc.to<JsonObject>(), true);
    if (doc.overflowed() || !doc.is<JsonObject>())
      return false;
    String json;
    serializeJson(doc, json);
    if (!json.length() || json.length()>3800 || json.length() != measureJson(doc))
      return false;
    nvs_handle_t h;
    if (nvs_open("sunrail", NVS_READWRITE, &h) != ESP_OK)
      return false;
    bool ok = nvs_set_str(h, storageKey(), json.c_str()) == ESP_OK &&
              nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
  }
  void newAccessKey() {
    snprintf(apKey, sizeof apKey, "%08lx%08lx", (unsigned long)esp_random(),
             (unsigned long)esp_random());
  }
  bool resetKey() {
    Config next = *this;
    next.newAccessKey();
    snprintf(next.admin, sizeof next.admin, "%08lx%08lx",
             (unsigned long)esp_random(), (unsigned long)esp_random());
    if (!next.store())
      return false;
    *this = next;
    auto &console=localConsole();
    console.printf("Save setup Wi-Fi key: %s\n", apKey);
    console.printf("Save your new web login: admin / %s\n", admin);
    return true;
  }
  bool load(bool pending = false) {
    // Keep the original Preferences namespace and string encoding. Distinguish
    // an absent key from a failed read, bad schema or allocation failure.
    nvs_handle_t h;
    auto rc = nvs_open("sunrail", NVS_READONLY, &h);
    if (rc == ESP_ERR_NVS_NOT_FOUND)
      return !pending && resetKey();
    if (rc != ESP_OK)
      return false;
    size_t size = 0;
    const char *key=storageKey();
    rc = nvs_get_str(h, key, nullptr, &size);
#if defined(SUNRAIL_WIRED) || (defined(SUNRAIL_VICTRON) && !defined(SUNRAIL_C6))
    const bool migrate=rc==ESP_ERR_NVS_NOT_FOUND;
    if(migrate){
      key="config";
      rc=nvs_get_str(h,key,nullptr,&size);
    }
#endif
    if (rc != ESP_OK || size < 3 || size > 3801) {
      nvs_close(h);
      return rc == ESP_ERR_NVS_NOT_FOUND && !pending && resetKey();
    }
    std::unique_ptr<char[]> json(new (std::nothrow) char[size]);
    bool ok = json && nvs_get_str(h, key, json.get(), &size) == ESP_OK;
    nvs_close(h);
    if (!ok)
      return false;
    DynamicJsonDocument doc(8192);
    Config next;
    const char *record = json.get();
    if (deserializeJson(doc, record)) return false;
#if defined(SUNRAIL_VICTRON) && !defined(SUNRAIL_C6)
    // Import the earlier WROOM without writing its record. Never import output
    // assignments or a BMS session. Keep broker TLS and access credentials.
    if(migrate){
      if(doc["heltec"]==true || !doc["bms"].is<bool>())return false;
      bool previouslyPaired=doc["bms"].as<bool>();
      bool tls=doc["plant"]["tls"]==1;
      doc.remove("plant");
      PlantConfig blank;
      blank.tls=tls;
      blank.write(doc.createNestedObject("plant"));
      for(auto field:{"bms","relayWrite","bmsWrite","schedule"}) doc[field]=false;
      if(previouslyPaired){doc["remote"]=false;doc["veWrite"]=false;}
      doc["limitCap"]=0;doc["relayMode"]=0;
      if(doc.overflowed())return false;
    }
#endif
#ifdef SUNRAIL_WIRED
    // Import only a legacy V3 monitor. Keep its original NVS key intact.
    // Never arm outputs or automatically start a new battery transport.
    if(migrate){
      if(pending || doc["heltec"]!=true || !doc.containsKey("bleMac") ||
         doc["brx"]!=-1 || doc["btx"]!=-1) return false;
      doc.remove("inputs");doc.remove("bleMac");doc.remove("bleType");
      doc["brx"]=6;doc["btx"]=7;doc["bms"]=false;
      doc["relayPin"]=47;doc["relayLow"]=true;
      if(doc["relayMode"]!=0 || doc["remote"]==true || doc.overflowed())return false;
    }
#endif
#ifdef SUNRAIL_C6
    // rc3 doesn't have a mode field. Migrate in RAM only, even on trial boot.
    // Never write the previous NVS record before the user explicitly saves.
    if (!doc.containsKey("veDuplex")) {
      doc["vrx"]=18; doc["vtx"]=19;
      doc["veDuplex"]=false;
      if (doc.overflowed()) return false;
    }
#endif
#ifdef SUNRAIL_VICTRON
    if(doc.containsKey("soloCap")){
      if(!doc["soloCap"].is<int>())return false;
      doc["limitCap"]=doc["soloCap"].as<int>();
    }
#endif
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_VICTRON)
    if(doc["mbRead"]==true){
      doc["plant"]["modbus"]=1;
      doc["plant"]["ackRegister"]=int(doc["mbAck"]==true);
      if(doc.overflowed())return false;
    }
#endif
    if (!next.read(doc.as<JsonObject>(),nullptr,true))return false;
    if (!*next.apKey) {
      // Migrate pre-0.2 configurations only outside a trial boot.
      if (pending)
        return false;
      next.newAccessKey();
      if (!next.store())
        return false;
      localConsole().printf("Save setup Wi-Fi key: %s\n", next.apKey);
    }
    *this = next;
    return true;
  }
};
