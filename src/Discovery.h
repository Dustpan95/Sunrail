#pragma once
#include "Config.h"

namespace integrations {
struct Sensor { const char *source,*key,*name,*unit,*kind; };
constexpr Sensor sensors[]={
  {"victron","pv_w","Solar power","W","power"},
  {"victron","pv_v","Solar voltage","V","voltage"},
  {"victron","pv_a","Solar current","A","current"},
  {"victron","out_v","Charger voltage","V","voltage"},
  {"victron","out_a","Charger current","A","current"},
  {"victron","out_w","Charger output","W","power"},
  {"victron","stage","Charge stage code","",""},
  {"victron","error","Charger error code","",""},
  {"victron","temp_c","Controller temperature","°C","temperature"},
  {"victron","today_kwh","Solar yield today","kWh","energy"},
  {"victron","system_kwh","Lifetime solar yield","kWh","energy"},
  {"bms","v","Battery voltage","V","voltage"},
  {"bms","a","Battery current","A","current"},
  {"bms","soc","Battery charge","%","battery"},
  {"bms","protect","Battery protection mask","",""},
  {"jbd_ble","v","JBD BLE voltage","V","voltage"},
  {"jbd_ble","a","JBD BLE current","A","current"},
  {"jbd_ble","soc","JBD BLE charge","%","battery"},
  {"jbd_ble","protect","JBD BLE protection mask","",""},
  {"victron_ble","pv_w","Victron BLE solar power","W","power"},
  {"victron_ble","out_v","Victron BLE voltage","V","voltage"},
  {"victron_ble","out_a","Victron BLE current","A","current"},
  {"victron_ble","today_kwh","Victron BLE yield today","kWh","energy"},
  {"victron_ble","stage","Victron BLE charge stage code","",""},
  {"victron_ble","error","Victron BLE error code","",""}
};
constexpr size_t count=sizeof sensors/sizeof *sensors;

// One retained packet per sensor so the existing command/telemetry buffer suffices.
template<class Publish>
bool announce(const Config &cfg,const char *id,size_t index,Publish publish){
  const auto &s=sensors[index];
  char topic[128],unique[96];
  snprintf(unique,sizeof unique,"%s_%s_%s",id,s.source,s.key);
  snprintf(topic,sizeof topic,"homeassistant/sensor/%s/config",unique);
  if(!cfg.haDiscovery || (!strcmp(s.source,"bms")&&!cfg.bms) ||
     (!strcmp(s.source,"jbd_ble")&&!cfg.jbdBle)||(!strcmp(s.source,"victron_ble")&&!cfg.vicBle))
    return publish(topic,"");
  DynamicJsonDocument doc(1792);
  char live[120],lwt[112],value[152],valid[184];
  snprintf(live,sizeof live,"%s/%s/live",cfg.topic,s.source);
  snprintf(lwt,sizeof lwt,"%s/availability",cfg.topic);
  snprintf(value,sizeof value,"{{ value_json.%s | default(none) }}",s.key);
  snprintf(valid,sizeof valid,"{{ 'online' if value_json.ok and value_json.%s is number else 'offline' }}",s.key);
  auto device=doc.createNestedObject("device");
  device.createNestedArray("identifiers").add(id);
  device["name"]=cfg.name;device["model"]=sunrail::Profile;device["manufacturer"]="Sunrail";
  device["sw_version"]=sunrail::Version;
  doc["unique_id"]=unique;doc["name"]=s.name;doc["state_topic"]=live;
  doc["value_template"]=value;
  doc["expire_after"]=cfg.period*3+10;
  doc["availability_mode"]="all";
  auto availability=doc.createNestedArray("availability");
  availability.createNestedObject()["topic"]=lwt;
  auto link=availability.createNestedObject();
  link["topic"]=live;link["value_template"]=valid;
  if(*s.kind){
    doc["device_class"]=s.kind;doc["unit_of_measurement"]=s.unit;
    doc["state_class"]=!strcmp(s.kind,"energy")?"total_increasing":"measurement";
  }
  if(doc.overflowed() || measureJson(doc)>1900)return false;
  String body;
  serializeJson(doc,body);
  return body.length()==measureJson(doc) && publish(topic,body.c_str());
}
}
