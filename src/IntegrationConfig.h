#pragma once
#include <ArduinoJson.h>
#include <cstring>
#include <cctype>

namespace integrations {
enum Mode { Off, ZigbeeEd, MatterWifi, MatterThread };
constexpr unsigned capabilities = 0
#ifdef SUNRAIL_BLE
  | 1
#endif
#ifdef SUNRAIL_ZB
  | 2
#endif
#ifdef SUNRAIL_MATTER
  | 4
#ifdef SUNRAIL_C6
  | 8
#endif
#endif
  ;
inline bool mac(const char *s) {
  if (strlen(s)!=17 || !strcmp(s,"00:00:00:00:00:00") || !strcasecmp(s,"ff:ff:ff:ff:ff:ff")) return false;
  for(int i=0;i<17;++i)
    if(i%3==2 ? s[i]!=':' : !isxdigit((unsigned char)s[i]))return false;
  return true;
}
struct Options {
  bool haDiscovery=false, haRetire=false;
  bool jbdBle=false, vicBle=false;
  int jbdType=0, radioMode=0;
  char jbdAddr[18]={}, vicAddr[18]={}, vicKey[33]={};
  bool radios() const {return jbdBle||vicBle||radioMode;}
  void writeOptions(JsonObject o,bool saved) const {
    if(!saved){
      o["radioFeatures"]=capabilities;
#ifdef SUNRAIL_MATTER
      o["radioBuild"]="sunrail-radio-matter";
#elif defined(SUNRAIL_ZB)
      o["radioBuild"]="sunrail-radio-zigbee";
#elif defined(SUNRAIL_BLE)
      o["radioBuild"]="sunrail-radio-ble";
#endif
    }
    if(!saved || haDiscovery)o["haDiscovery"]=haDiscovery;
    if(saved && haRetire)o["haRetire"]=true;
    if(!saved || radioMode)o["radioMode"]=radioMode;
    if((!saved && (capabilities&1)) || jbdBle || vicBle || *vicKey || *jbdAddr || *vicAddr){
      o["jbdBle"]=jbdBle;o["vicBle"]=vicBle;
      o["jbdAddr"]=jbdAddr;o["vicAddr"]=vicAddr;o["jbdType"]=jbdType;
      if(saved)o["vicKey"]=vicKey;
      else o["vicKeySet"]=bool(*vicKey);
    }
  }
  template<size_t N> static bool text(JsonObject o,const char *k,char (&dest)[N]){
    if(!o.containsKey(k))return true;
    if(!o[k].is<const char*>())return false;
    const auto value=o[k].as<JsonString>();
    if(value.size()>=N || value.size()!=strlen(value.c_str()))return false;
    memcpy(dest,value.c_str(),value.size()+1);return true;
  }
  bool readOptions(JsonObject o,bool loading,const char *host){
    for(auto k:{"haDiscovery","jbdBle","vicBle","forgetVicKey"})
      if(o.containsKey(k)&&!o[k].is<bool>())return false;
    for(auto k:{"radioMode","jbdType"})
      if(o.containsKey(k)&&!o[k].is<int>())return false;
    bool old=haDiscovery;
    haDiscovery=o["haDiscovery"]|haDiscovery;
    haRetire=!haDiscovery && (loading ? (o["haRetire"]|false) : old||haRetire);
    if(haDiscovery && !*host)return false;
    jbdBle=o["jbdBle"]|jbdBle;vicBle=o["vicBle"]|vicBle;
    radioMode=o["radioMode"]|radioMode;jbdType=o["jbdType"]|jbdType;
    if(radioMode<0||radioMode>3||jbdType<0||jbdType>1)return false;
    char key[33]={},address[18]={};
    if(!text(o,"vicKey",key)||!text(o,"jbdAddr",jbdAddr)||!text(o,"vicAddr",address))return false;
    if(o.containsKey("vicAddr")){
      if(strcasecmp(address,vicAddr))vicKey[0]=0;
      memcpy(vicAddr,address,sizeof address);
    }
    if(o["forgetVicKey"]==true)vicKey[0]=0;
    else if(*key)memcpy(vicKey,key,sizeof key);
    if((*jbdAddr||jbdBle)&&!mac(jbdAddr))return false;
    if((*vicAddr||vicBle||*vicKey)&&!mac(vicAddr))return false;
    if((*vicKey||vicBle)&&(strlen(vicKey)!=32||strspn(vicKey,"0123456789ABCDEFabcdef")!=32))return false;
    if(jbdBle&&vicBle&&!strcasecmp(jbdAddr,vicAddr))return false;
    if(radioMode && (jbdBle||vicBle))return false;
    // An OTA build with a different radio stack must still boot with the old NVS record.
    if(!(capabilities&1)&&(jbdBle||vicBle)){
      if(!loading)return false;
      jbdBle=vicBle=false;
    }
    if(radioMode && !(capabilities&(1u<<radioMode))){
      if(!loading)return false;
      radioMode=Off;
    }
    return true;
  }
};
}
