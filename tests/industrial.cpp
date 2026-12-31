#include "Outputs.h"
#include <cassert>
#include <iostream>
// Keep the production MBAP parser, client permissions, buffering and timer.
#define ARDUINO_ARCH_ESP32
#include "Modbus.h"
#undef ARDUINO_ARCH_ESP32
int main(){
  Relay relay;Acquisition bus;Config cfg;
  Modbus mb;
  auto tick=[&](bool allow=true){mb.run(allow,cfg,bus,relay);};
  tick();assert(!mb.started);
  assert(cfg.load());
  DynamicJsonDocument doc(8192);
  OutputRule source;
  strcpy(source.label,"Enclosure fan");
  source.write(doc.to<JsonObject>());
  source.label[0]=0;
  assert(doc["label"]=="Enclosure fan");
  cfg.write(doc.to<JsonObject>());
  doc["plant"]["modbus"]=1;
  doc["opcMonitor"]=true;
  Config next=cfg;
  assert(!next.read(doc.as<JsonObject>()));
  doc["host"]="example.test";
  next=cfg;
  assert(next.read(doc.as<JsonObject>())&&next.store());
  assert(cfg.load(true)&&cfg.opcMonitor&&cfg.plant.modbus);
  doc["plant"]["ackRegister"]=1;
#ifdef SUNRAIL_VICTRON
  Config bad=cfg;
  assert(!bad.read(doc.as<JsonObject>()));
#else
  assert(next.read(doc.as<JsonObject>()));
#endif
  tick(false);assert(!mb.started);
  clockMs=25000;bus.samples[0]={37.22,clockMs,0};bus.samples[1]={100,clockMs,0};
  bus.samples[3]={13.14,clockMs,0};bus.samples[4]={7.5,clockMs,0};
  bus.samples[8]={-1.5,clockMs,0};bus.samples[11]={1.75,clockMs,0};
  tick();assert(mb.started);
  localPeer=false;
  int client=mb.server.connectPeer();tick();assert(!mb.linked&&mb.rejected==1);close(client);
  localPeer=true;client=mb.server.connectPeer();tick();assert(mb.linked);
  uint8_t q[12]={3,9,0,0,0,6,1,4,0,32,0,16},res[64]={};
  auto ask=[&](int expected){
    for(size_t i:{size_t(5),size_t(7)}){
      assert(send(client,q+(i==5?0:5),i,0)==ssize_t(i));
      for(int k=0;k<100;k++){tick();if(mb.used==(i==5?5u:0u))break;usleep(1000);}
      assert(mb.used==(i==5?5u:0u));
    }
    assert(recv(client,res,expected,MSG_WAITALL)==expected);
    assert(res[0]==3&&res[1]==9&&res[6]==1&&res[5]+6==expected);
  };
  auto word=[&](int i){return wire::be(res+9+2*i);};
  ask(41);
  assert(word(0)==1&&word(1)==3722&&word(2)==100&&word(3)==0x8000&&word(4)==1314&&word(5)==75);
  assert(int16_t(word(8))==-15&&word(9)==175);
  q[7]=3;q[9]=0;q[11]=22;ask(53);assert(word(0)==1&&word(4)==100);
#ifdef SUNRAIL_VICTRON
  assert(word(13)==0x8000);
#endif
  q[9]=21;q[11]=2;ask(9);assert(res[8]==2);
  q[9]=32;q[11]=0;ask(9);assert(res[8]==3);
  q[7]=6;q[9]=100;q[11]=1;relay.unacked=3;ask(9);assert(res[8]==2&&relay.unacked==3);
#ifndef SUNRAIL_VICTRON
  cfg.plant.ackRegister=1;ask(12);assert(!relay.unacked);
#endif
  q[9]=13;ask(9);assert(!relay.heat&&!relay.active.load()&&res[8]==2);
  clockMs+=8001;tick();assert(!mb.linked);close(client);
  client=mb.server.connectPeer();tick();q[7]=4;q[9]=32;q[11]=2;ask(13);
  assert(!word(0)&&word(1)==0x8000);
  tick(false);assert(!mb.started&&!mb.linked);close(client);
  std::cout<<sunrail::Profile<<" Modbus loopback passed: subnet, split TCP frames, maps, staleness, disabled writes, timeout and OTA stop\n";
}
