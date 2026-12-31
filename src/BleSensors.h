#pragma once
#include "heltec/Battery.h"
#include "InstantReadout.h"
#include <NimBLEDevice.h>
#include <mbedtls/aes.h>

namespace blemon {
using namespace integrations;
struct Chunk {uint64_t at; uint8_t data[140]; size_t size;};
struct Peer {char mac[18];bool vic;int rssi,type;};
static QueueHandle_t parts=nullptr,battery=nullptr,solar=nullptr,devices=nullptr;
static std::atomic<bool> overflow{false},requested{false};
static std::atomic<const char*> status{"Off"};
static std::atomic<uint32_t> scanUntil{0};
static const Options *opt;
static heltec::Snapshot pack;
static Solar mppt;
static Peer found[10];
static unsigned count=0;
static bool started=false;
static bool scanning(){return int32_t(scanUntil.load()-millis())>0 && scanUntil.load()!=0;}

inline bool decrypt(const uint8_t *key,uint8_t *iv,const uint8_t *input,uint8_t *out){
  mbedtls_aes_context ctx;
  mbedtls_aes_init(&ctx);
  size_t off=0;
  uint8_t block[16]={};
  bool ok=!mbedtls_aes_setkey_enc(&ctx,key,128) &&
    !mbedtls_aes_crypt_ctr(&ctx,12,&off,iv,block,input,out);
  mbedtls_aes_free(&ctx);
  return ok;
}
class Observer : public NimBLEScanCallbacks {
  Solar current;
  uint8_t key[16]={};
public:
  void init(){
    if(opt->vicBle)for(unsigned i=0;i<16;++i){
      char pair[]={opt->vicKey[2*i],opt->vicKey[2*i+1],0};
      key[i]=strtoul(pair,nullptr,16);
    }
  }
  void onResult(const NimBLEAdvertisedDevice *d) override {
    const auto address=d->getAddress().toString();
    const auto data=d->getManufacturerData();
    const auto p=reinterpret_cast<const uint8_t*>(data.data());
    bool vic=data.size()==22 && wire::le(p)==0x02e1 && p[2]==0x10 && p[6]==1;
    if(vic && opt->vicBle && !strcasecmp(opt->vicAddr,address.c_str()) &&
       current.parse(p,data.size(),uptimeMs(),key,decrypt)) xQueueOverwrite(solar,&current);
    if(scanning() && (vic || d->isAdvertisingService(NimBLEUUID(uint16_t(0xff00))))){
      Peer peer{{},vic,d->getRSSI(),d->getAddress().getType()};
      strlcpy(peer.mac,address.c_str(),sizeof peer.mac);
      xQueueSend(devices,&peer,0);
    }
  }
};
inline void notify(NimBLERemoteCharacteristic*,uint8_t *data,size_t n,bool){
  Chunk c{};
  if(!n||n>sizeof c.data){overflow=true;return;}
  c.at=uptimeMs();c.size=n;memcpy(c.data,data,n);
  if(xQueueSend(parts,&c,0)!=pdTRUE)overflow=true;
}
inline void scan(){
  auto scanner=NimBLEDevice::getScan();
  if((opt->vicBle||scanning())&&!scanner->isScanning())scanner->start(2000);
}
inline void poll(NimBLEClient &client){
  auto svc=client.getService(NimBLEUUID(uint16_t(0xff00)));
  if(!svc)return;
  auto in=svc->getCharacteristic(NimBLEUUID(uint16_t(0xff01)));
  auto out=svc->getCharacteristic(NimBLEUUID(uint16_t(0xff02)));
  if(!in||!out||!in->canNotify()||!(out->canWrite()||out->canWriteNoResponse()))return;
  xQueueReset(parts);overflow=false;
  if(!in->subscribe(true,notify))return;
  heltec::Receiver rx;
  rx.fourOnly=false;
  bool cells=false;
  int failed=0;
  while(client.isConnected() && !overflow && failed<3){
    scan();
    heltec::Read read(cells);
    rx.arm(read,uptimeMs());
    if(!out->writeValue(read.bytes,sizeof read.bytes,!out->canWriteNoResponse()))break;
    bool ok=false;
    while(!overflow && client.isConnected() && rx.expected && !rx.expire(uptimeMs())){
      Chunk c;
      if(xQueueReceive(parts,&c,pdMS_TO_TICKS(70))&&rx.feed(c.data,c.size,c.at)){ok=true;break;}
    }
    if(ok){
      status="JBD connected";failed=0;
      xQueueOverwrite(battery,&rx.sample);
    }else ++failed;
    cells=!cells && ok;
    delay(700);
  }
}
inline void worker(void*){
  if(NimBLEDevice::init("Sunrail")){
    static Observer observer;
    observer.init();
    auto scanner=NimBLEDevice::getScan();
    scanner->setScanCallbacks(&observer,true);
    scanner->setMaxResults(0);scanner->setInterval(160);scanner->setWindow(42);
    scanner->setActiveScan(true);
    auto client=opt->jbdBle ? NimBLEDevice::createClient() : nullptr;
    if(client)client->setConnectTimeout(3500);
    if(!opt->jbdBle||client){
      status="Ready";
      for(;;){
        if(client&&!scanning()){
          status="Connecting to JBD";
          scanner->stop();
          if(client->connect(NimBLEAddress(std::string(opt->jbdAddr),opt->jbdType)))poll(*client);
          if(client->isConnected())client->disconnect();
          heltec::Snapshot empty{};
          xQueueOverwrite(battery,&empty);
          status="JBD retry";
        }
        for(int i=0;i<50;++i){scan();delay(100);}
      }
    }
  }
  status="BLE unavailable";vTaskDelete(nullptr);
}
inline void start(const Options &config){
  if(started)return;
  started=true;opt=&config;
  status="Starting";
  parts=xQueueCreate(8,sizeof(Chunk));battery=xQueueCreate(1,sizeof(pack));
  solar=xQueueCreate(1,sizeof(mppt));devices=xQueueCreate(12,sizeof(Peer));
  if(!parts||!battery||!solar||!devices||xTaskCreate(worker,"sensor-ble",6144,nullptr,1,nullptr)!=pdPASS)
    status="BLE unavailable";
}
inline void discover(const Options &config){
  count=0;scanUntil=millis()+10000;start(config);
}
inline void receive(){
  if(!started)return;
  if(battery)xQueueReceive(battery,&pack,0);
  if(solar)xQueueReceive(solar,&mppt,0);
  Peer p;
  while(devices && xQueueReceive(devices,&p,0)){
    unsigned i=0;while(i<count&&strcmp(found[i].mac,p.mac))++i;
    if(i<10){found[i]=p;if(i==count)++count;}
  }
}
inline void jbd(JsonObject o){
  uint64_t now=uptimeMs();
  bool ok=pack.basic&&now-pack.basic<6000;
  o["ok"]=ok;
  if(!ok)return;
  auto &b=pack.pack;
  o["age_ms"]=now-pack.basic;o["v"]=b.v;o["a"]=b.a;o["soc"]=b.soc;
  o["protect"]=b.protect;o["cycles"]=b.cycles;o["fets"]=b.fets;
  o["remaining_ah"]=b.remaining;o["capacity_ah"]=b.capacity;
  auto t=o.createNestedArray("temps_c");for(int i=0;i<b.ntc;++i)t.add(b.temps[i]);
  auto c=o.createNestedArray("cells_mv");
  if(pack.cells && now-pack.cells<6000&&b.count==b.series)
    for(int i=0;i<b.count;++i)c.add(b.mv[i]);
}
inline void report(JsonObject o){
  o["status"]=status.load();o["scanning"]=scanning();
  if(scanning()||count){
    auto peers=o.createNestedArray("peers");
    for(unsigned i=0;i<count;++i){
      auto p=peers.createNestedObject();
      p["mac"]=found[i].mac;p["vic"]=found[i].vic;p["type"]=found[i].type;p["rssi"]=found[i].rssi;
    }
  }
  if(opt&&opt->jbdBle)jbd(o.createNestedObject("jbd"));
  if(opt&&opt->vicBle)mppt.report(o.createNestedObject("vic"),uptimeMs());
}
}
