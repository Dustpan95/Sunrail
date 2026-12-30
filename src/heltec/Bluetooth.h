#pragma once
#include <NimBLEDevice.h>
#include "Battery.h"
#if !defined(CONFIG_IDF_TARGET_ESP32S3) || !defined(WIFI_LoRa_32_V3)
#error Select the Heltec WiFi LoRa 32 V3
#endif

namespace heltec {
// All blocking GATT work stays outside the VE.Direct and web loop. A single
// latest-value mailbox prevents an HTTP stall replaying an old connection.
struct Chunk {uint64_t at; uint8_t data[135]; size_t size;};
struct Nearby {
  struct {char mac[18]; int type,rssi;} peers[10];
  unsigned count=0;
};
static QueueHandle_t chunks=nullptr, latest=nullptr, scans=nullptr;
static std::atomic<bool> scanRequested{false}, overflow{false};
enum State {Off,Starting,Scanning,Connecting,Discovering,Waiting,Online,Retry,Failed};
static std::atomic<State> state{Off};
inline const char *status() {
  constexpr const char *labels[]={"Disabled","Starting","Scanning","Connecting","Checking FF00",
    "Waiting for data","Connected","Retrying","BLE unavailable"};
  return labels[state.load()];
}
inline void discover(WebServer &server,bool startScan) {
  if(!scans || state==Failed){server.send(503,"text/plain","BLE unavailable");return;}
  if(startScan && state!=Scanning && !scanRequested.load()){
    xQueueReset(scans);
    scanRequested=true;
  }
  Nearby results{};
  if(!xQueuePeek(scans,&results,0)){server.send(202,"application/json","{}");return;}
  DynamicJsonDocument doc(2048);
  auto devices=doc.createNestedArray("devices");
  for(unsigned i=0;i<results.count;++i){
    auto row=devices.createNestedObject();
    row["address"]=results.peers[i].mac;
    row["type"]=results.peers[i].type;
    row["rssi"]=results.peers[i].rssi;
  }
  String out;serializeJson(doc,out);
  server.send(200,"application/json",out);
}
inline void scanOnce(){
  state=Scanning;
  auto *scanner=NimBLEDevice::getScan();
  scanner->setActiveScan(true);
  scanner->setMaxResults(36);
  scanner->setInterval(120);scanner->setWindow(55);
  Nearby records{};
  {
    auto list=scanner->getResults(4500);
    for(int i=0;i<list.getCount() && records.count<10;++i){
      auto *d=list.getDevice(i);
      if(!d || !d->isAdvertisingService(NimBLEUUID(uint16_t(0xff00))))continue;
      auto &row=records.peers[records.count++];
      strlcpy(row.mac,d->getAddress().toString().c_str(),sizeof row.mac);
      row.type=d->getAddress().getType();
      row.rssi=d->getRSSI();
    }
  }
  scanner->clearResults();
  xQueueOverwrite(scans,&records);
  state=Off;
}
inline void notify(NimBLERemoteCharacteristic*,uint8_t *data,size_t length,bool){
  Chunk item{};
  if(!length || length>sizeof item.data){overflow=true;return;}
  item.at=uptimeMs();item.size=length;memcpy(item.data,data,length);
  if(xQueueSend(chunks,&item,0)!=pdTRUE)overflow=true;
}
inline void poll(NimBLEClient &client,Receiver &rx) {
  state=Discovering;
  auto *service=client.getService(NimBLEUUID(uint16_t(0xff00)));
  if(!service)return;
  auto *out=service->getCharacteristic(NimBLEUUID(uint16_t(0xff02)));
  auto *in=service->getCharacteristic(NimBLEUUID(uint16_t(0xff01)));
  if(!in || !out || !in->canNotify() || !(out->canWriteNoResponse() || out->canWrite()))return;
  xQueueReset(chunks);overflow=false;
  if(!in->subscribe(true,notify))return;
  state=Waiting;
  bool cells=false;
  unsigned failures=0;
  while(client.isConnected() && !overflow && failures<3){
    const Read request(cells);
    rx.arm(request,uptimeMs());
    if(!out->writeValue(request.bytes,sizeof request.bytes,!out->canWriteNoResponse()))return;
    while(client.isConnected() && !overflow && !rx.expire(uptimeMs())){
      Chunk part;
      if(xQueueReceive(chunks,&part,pdMS_TO_TICKS(80)) &&
         rx.feed(part.data,part.size,part.at))break;
      if(!rx.expected)break;
    }
    if(!client.isConnected() || overflow)return;
    const bool ok=(cells ? rx.sample.cells : rx.sample.basic)>=rx.asked;
    if(ok){
      failures=0;state=Online;
    } else ++failures;
    xQueueOverwrite(latest,&rx.sample);
    cells=!cells && ok;
    delay(600);
  }
}
inline void worker(void *arg){
  const auto &cfg=*static_cast<Config*>(arg);
  if(!NimBLEDevice::init("")){state=Failed;vTaskDelete(nullptr);return;}
  if(!cfg.bms){
    state=Off;
    for(;;){
      if(scanRequested.exchange(false))scanOnce();
      delay(100);
    }
  }
  auto *client=NimBLEDevice::createClient();
  if(!client){state=Failed;vTaskDelete(nullptr);return;}
  client->setConnectTimeout(5500);
  const NimBLEAddress peer(std::string(cfg.bleMac),cfg.bleType);
  Receiver rx;
  for(;;){
    state=Connecting;
    if(client->connect(peer))poll(*client,rx);
    state=Retry;
    rx.reset();
    xQueueOverwrite(latest,&rx.sample);
    if(client->isConnected())client->disconnect();
    delay(5000);
  }
}
inline void start(Config &cfg) {
  state=Starting;
  chunks=xQueueCreate(12,sizeof(Chunk));
  latest=xQueueCreate(1,sizeof(Snapshot));
  scans=xQueueCreate(1,sizeof(Nearby));
  if(!chunks || !latest || !scans ||
     xTaskCreate(worker,"jbd-ble",8192,&cfg,1,nullptr)!=pdPASS)state=Failed;
}
inline void receive(Acquisition &bus){
  Snapshot s;
  if(latest && xQueueReceive(latest,&s,0))s.apply(bus);
}
} // namespace heltec
