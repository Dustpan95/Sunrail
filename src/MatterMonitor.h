#pragma once
namespace mattermon {
bool start(bool thread);
bool pairable();
String pairingCode();
void refresh(bool healthy,bool producing);
const char *status();
inline void report(JsonObject o){
  o["status"]=status();
  o["pairable"]=pairable();
}
inline void tick(const Config &config,const Acquisition &bus,bool canStart){
  static bool attempted=false;
  static uint32_t at=0;
  if(!attempted){
    if(!canStart)return;
    attempted=true;
    const bool thread=config.radioMode==integrations::MatterThread;
    if(!start(thread))return;
    if(thread){
      // Matter selects Thread for provisioning. Restore the independent management STA.
      WiFi.mode(WIFI_STA);
      if(!WiFi.isConnected() && config.lan.apply<IPAddress>(WiFi))
        WiFi.begin(config.ssid,config.wifiKey);
    }
  }
  if(uint32_t(millis()-at)>=2000){
    at=millis();
    refresh(bus.veOK()&&bus.fresh(6)&&bus.samples[6].value==0,
            bus.veOK()&&bus.samples[1].value>0);
  }
}
}
