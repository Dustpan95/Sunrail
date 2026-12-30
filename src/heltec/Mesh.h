#pragma once
// Optional Meshtastic-compatible outbound reports. No received packet is
// forwarded to the application. Credentials stay in the local NVS namespace.
#include "MeshPolicy.h"
#include <libmeshtastic_leaf.h>
#include <Preferences.h>

namespace air {
namespace leaf=libmeshtastic_leaf;
using Node=leaf::libmeshtastic_leaf;
enum State {Disabled,Starting,Ready,Fault};
static std::atomic<State> state{Disabled};
static std::atomic<uint32_t> accepted{0},refused{0};
static QueueHandle_t reports=nullptr;
static Channel channel;
inline const char *status(){
  constexpr const char *labels[]={"Off","Starting","Ready","Unavailable"};
  return labels[state.load()];
}
inline bool provision(const char *line) {
  Channel next;
  if(strcmp(line,"MESH-OFF") && !next.parse(line))return false;
  Preferences store;
  if(!store.begin("sr-radio",false))return false;
  bool ok=store.putBytes("channel",&next,sizeof next)==sizeof next;
  store.end();
  return ok;
}
inline bool identity(Node &node){
  struct Keys {uint8_t pub[32],priv[32];} keys{};
  Preferences store;
  if(!store.begin("sr-radio",false))return false;
  if(store.isKey("identity")){
    if(store.getBytes("identity",&keys,sizeof keys)!=sizeof keys)return false;
  }else{
    if(!Node::generateKeyPair(keys.pub,keys.priv) ||
       store.putBytes("identity",&keys,sizeof keys)!=sizeof keys)return false;
  }
  store.end();
  if(!Node::isUsablePublicKey(keys.pub))return false;
  node.setMyPublicKey(keys.pub);
  node.setMyPrivateKey(keys.priv);
  return node.getNodeNum()!=0;
}
inline void worker(void*){
  static Module module(8,14,12,13);
  static SX1262 radio(&module);
  static Node node;
  leaf::MeshConfig options;
  options.radio.region=leaf::REGION_US;
  options.radio.preset=leaf::PRESET_LONG_FAST;
  options.radio.channelNum=channel.slot;
  options.radio.txPower=10;
  options.hopLimit=2;
  SPI.begin(9,11,10,8);
  node.setNodeInfoInterval(0);
  node.setSendAcks(false);
  node.setReliableAttempts(1,1);
  if(!channel.valid() || !node.setChannel(channel.key,32,"Sunrail") ||
     radio.begin(915.0f,250.0f,11,5,RADIOLIB_SX126X_SYNC_WORD_PRIVATE,10,16,1.8f)!=0 ||
     radio.setDio2AsRfSwitch(true)!=0 || radio.setCurrentLimit(140.0f)!=0 ||
     radio.setCRC(2)!=0 || !node.begin(options,&radio) || !identity(node)){
    state=Fault;vTaskDelete(nullptr);return;
  }
  state=Ready;
  Pace clock;
  for(;;){
    node.update();
    Report r;
    if(xQueueReceive(reports,&r,pdMS_TO_TICKS(10)) && clock.due(r,uptimeMs())){
      if(node.sendText(r.text))++accepted;
      else ++refused;
    }
  }
}
inline void start(){
  Preferences store;
  if(!store.begin("sr-radio",true))return;
  bool loaded=store.getBytes("channel",&channel,sizeof channel)==sizeof channel;
  store.end();
  if(!loaded || !channel.valid())return;
  state=Starting;
  reports=xQueueCreate(1,sizeof(Report));
  if(!reports || xTaskCreate(worker,"sunrail-mesh",14336,nullptr,1,nullptr)!=pdPASS)state=Fault;
}
inline void publish(const Acquisition &bus){
  static uint64_t at=0;
  uint64_t now=uptimeMs();
  if(state!=Ready || now-at<1000 || now<15000)return;
  at=now;
  Report r;
  r.fill(bus,now);
  xQueueOverwrite(reports,&r);
}
} // namespace air
