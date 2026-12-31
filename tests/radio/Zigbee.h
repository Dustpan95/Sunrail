#pragma once
#include <atomic>
#include <array>
#include <functional>
#include <map>
using std::isfinite;
enum Kind {ZIGBEE_DC_MEASUREMENT_TYPE_VOLTAGE,ZIGBEE_DC_MEASUREMENT_TYPE_CURRENT,ZIGBEE_DC_MEASUREMENT_TYPE_POWER};
constexpr int ZIGBEE_END_DEVICE=7;
using QueueHandle_t = void *;
static std::array<uint8_t,64> memory;
static size_t bytes;
static bool saved=false;
static std::function<void()> task,onDelay;
static QueueHandle_t xQueueCreate(unsigned n,size_t size){
  assert(n==1 && size<=memory.size());bytes=size;return memory.data();
}
static void xQueueOverwrite(void *dst,const void *src){memcpy(dst,src,bytes);}
static bool xQueuePeek(void *src,void *dst,int){memcpy(dst,src,bytes);return true;}
constexpr int pdPASS=1;
static int xTaskCreate(void(*fn)(void*),const char*,int,void*,int,void*){task=[=](){fn(nullptr);};return pdPASS;}
static void vTaskDelete(void*){}
static void delay(unsigned ms){clockMs+=ms;onDelay();}
static int nvs_open(const char *key,int,unsigned *h){assert(!strcmp(key,"sunrail-zb"));*h=1;return 0;}
static int nvs_get_u8(unsigned,const char*,uint8_t *v){*v=saved;return 0;}
static int nvs_set_u8(unsigned,const char*,uint8_t v){saved=v;return 0;}
static int nvs_commit(unsigned){return 0;}
static void nvs_close(unsigned){}
constexpr int ESP_OK=0,NVS_READWRITE=1,NVS_READONLY=0;
using nvs_handle_t=unsigned;
static int ezb_get_current_channel(){return 20;}
struct ZigbeeElectricalMeasurement{
  int id;
  std::map<Kind,int> values,divisor;
  ZigbeeElectricalMeasurement(int i):id(i){}
  bool setManufacturerAndModel(const char *a,const char *b){return !strcmp(a,"Sunrail")&&!strcmp(b,"Sunrail-DC");}
  bool addDCMeasurement(Kind){return true;}
  bool setDCMultiplierDivisor(Kind k,int m,int d){assert(m==1);divisor[k]=d;return true;}
  bool setDCMeasurement(Kind k,int v){values[k]=v;return true;}
  void reportDC(Kind){}
  void setDCReporting(Kind,int,int,int){}
};
static struct {
  bool up=false,link=false,erase=false;
  ZigbeeElectricalMeasurement *meters[3]={};
  bool role(int mode,bool reset){assert(mode==ZIGBEE_END_DEVICE);erase=reset;return true;}
  void setTimeout(int){}
  bool addEndpoint(ZigbeeElectricalMeasurement *m){meters[m->id]=m;return true;}
  bool begin(){return up=true;}
  bool started(){return up;}
  bool connected(){return link;}
  void stop(){up=false;}
  void start(){up=true;}
} Zigbee;
