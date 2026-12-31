#pragma once
#include <Zigbee.h>

// Zigbee HA metering interface, server-only. Endpoint 1 = panel, 2 = charger output.
// The separate worker owns the Zigbee stack. The acquisition loop never waits for a join.
namespace zbmeter {
enum State { Idle, Starting, Joining, Joined, Expired, Failed, Rejoining };
static std::atomic<State> state{Idle};
static std::atomic<unsigned> channel{0};
static std::atomic<uint32_t> began{0};
static std::atomic<bool> retry{false};
struct Reading {int16_t voltage,current,power;};
struct SamplePair {Reading panel,charger; uint32_t at;};
static QueueHandle_t box=nullptr;
static constexpr auto V=ZIGBEE_DC_MEASUREMENT_TYPE_VOLTAGE;
static constexpr auto A=ZIGBEE_DC_MEASUREMENT_TYPE_CURRENT;
static constexpr auto W=ZIGBEE_DC_MEASUREMENT_TYPE_POWER;
static constexpr uint32_t window=120000;

inline bool remembered(bool save=false,bool joined=false){
  nvs_handle_t h;
  if(nvs_open("sunrail-zb",save?NVS_READWRITE:NVS_READONLY,&h)!=ESP_OK)return false;
  uint8_t value=0;
  bool ok=save ? (nvs_set_u8(h,"paired",joined)==ESP_OK && nvs_commit(h)==ESP_OK)
               : (nvs_get_u8(h,"paired",&value)==ESP_OK && value==1);
  nvs_close(h);
  return ok;
}
inline bool endpoint(ZigbeeElectricalMeasurement &m){
  if(!m.setManufacturerAndModel("Sunrail","Sunrail-DC"))return false;
  for(auto kind:{V,A,W})
    if(!m.addDCMeasurement(kind)||!m.setDCMultiplierDivisor(kind,1,kind==V?100:kind==A?10:1)
       ||!m.setDCMeasurement(kind,INT16_MIN))return false;
  return Zigbee.addEndpoint(&m);
}
inline void send(ZigbeeElectricalMeasurement &m,const Reading &r,bool refresh){
  for(auto kind:{V,A,W}){
    if(refresh)m.setDCReporting(kind,5,60,1);
    if(m.setDCMeasurement(kind,kind==V?r.voltage:kind==A?r.current:r.power) && refresh)
      m.reportDC(kind);
  }
}
inline void worker(void*){
  const bool saved=remembered();
  // Only a deliberate new join clears Zigbee network state. Never erase Wi-Fi or Sunrail NVS.
  if(Zigbee.role(ZIGBEE_END_DEVICE,!saved)){
    static ZigbeeElectricalMeasurement panel(1),charger(2);
    Zigbee.setTimeout(10000);
    if(endpoint(panel)&&endpoint(charger)&&Zigbee.begin()){
      began=millis();state=saved?Rejoining:Joining;
      bool paired=saved;
      uint32_t report=0;
      for(;;){
        if(state==Expired){
          if(!retry.exchange(false)){delay(150);continue;}
          Zigbee.start();began=millis();state=Joining;
        }
        if(Zigbee.connected()){
          if(!paired){paired=remembered(true,true);}
          if(state!=Joined){channel=ezb_get_current_channel();report=0;}
          state=Joined;
          SamplePair value;
          if(xQueuePeek(box,&value,0) && uint32_t(millis()-value.at)<4000){
            bool refresh=!report||uint32_t(millis()-report)>=60000;
            send(panel,value.panel,refresh);send(charger,value.charger,refresh);
            if(refresh)report=millis();
          }
        }else if(paired)state=Rejoining;
        else if(uint32_t(millis()-began.load())>=window){
          Zigbee.stop();state=Zigbee.started()?Failed:Expired;
        }
        delay(1000);
      }
    }
  }
  state=Failed;vTaskDelete(nullptr);
}
inline bool join(){
  if(state==Expired){retry=true;return true;}
  if(state!=Idle)return false;
  box=xQueueCreate(1,sizeof(SamplePair));
  state=Starting;
  if(!box || xTaskCreate(worker,"sunrail-zb",6144,nullptr,1,nullptr)!=pdPASS)state=Failed;
  return state!=Failed;
}
inline int16_t scaled(double value){
  return isfinite(value)&&value>=-32767&&value<=32767 ? int16_t(round(value)):INT16_MIN;
}
inline void tick(const Acquisition &bus){
  if(!box)return;
  static uint32_t last=0;
  if(uint32_t(millis()-last)<1000)return;
  last=millis();
  auto read=[&](int i,int mul){return bus.fresh(i)?scaled(bus.samples[i].value*mul):int16_t(INT16_MIN);};
  SamplePair pair={{read(0,100),read(2,10),read(1,1)},
    {read(3,100),read(4,10),bus.fresh(3)&&bus.fresh(4)?scaled(bus.samples[3].value*bus.samples[4].value):int16_t(INT16_MIN)},last};
  xQueueOverwrite(box,&pair);
}
inline void report(JsonObject o){
  const char* const labels[]={"Ready to join","Starting","Searching channels 11–26","Joined","Join timed out","Zigbee unavailable","Rejoining"};
  State s=state.load();
  o["status"]=labels[s];o["join"]=s==Idle||s==Expired;
  o["paired"]=s==Joined||s==Rejoining;
  if(s==Joined)o["channel"]=channel.load();
  uint32_t elapsed=millis()-began.load();
  if(s==Joining && elapsed<window)o["seconds"]=(window-elapsed+999)/1000;
}
}
