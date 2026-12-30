#include "Acquisition.h"
#include "Config.h"
#include "heltec/Battery.h"
#include "heltec/MeshPolicy.h"
#include "heltec/Inputs.h"
#include <cassert>
#include <iostream>
#include <vector>
using Bytes=std::vector<uint8_t>;
Bytes reply(uint8_t cmd,int n,bool four=true){
  Bytes b(7+n,0);
  b[0]=0xdd;b[1]=cmd;b[3]=n;
  if(cmd==3) {
    b[4]=5;b[5]=0x1e;b[6]=255;b[7]=56;
    b[21]=32;b[23]=73;b[24]=2;b[25]=four?4:8;b[26]=2;
    b[27]=10;b[28]=161;b[29]=11;b[30]=7;
  } else for(int i=0;i<n;i+=2){b[4+i]=12;b[5+i]=200+i;}
  uint16_t sum=0;for(int i=2;i<n+4;i++)sum-=b[i];
  b[4+n]=sum>>8;b[5+n]=sum;b[6+n]=0x77;
  return b;
}
struct MockBus {
  uint8_t gpio[2]={255,255},reg=0,index=0,writes=0;
  bool fail=false,shortRead=false,output=false;
  void beginTransmission(unsigned addr){assert(addr==0x20);writes=0;}
  unsigned write(uint8_t r){assert(++writes==1);reg=r;return 1;}
  int endTransmission(bool stop){assert(!stop);return fail ? 1 : 0;}
  int requestFrom(int addr,int count){assert(addr==0x20 && count==2);index=0;return shortRead?1:2;}
  int read(){
    if(reg==0)return output?254:255;
    if(reg==0x12)return gpio[index++];
    assert(reg==0x0a || reg==2);
    return 0;
  }
};
void feedback(){
  heltec::Contacts inputs;
  MockBus bus;
  uint64_t now=0xffffff00ull;
  for(unsigned i=0;i<256;i++){
    bus.gpio[0]=~i;bus.gpio[1]=~(i>>4);
    heltec::pollContacts(bus,inputs,now);
    heltec::pollContacts(bus,inputs,now+49);
    assert(!inputs.valid(now+49)||inputs.settled!=i);
    heltec::pollContacts(bus,inputs,now+50);
    assert(inputs.valid(now+50) && inputs.settled==i);
    now+=80;
  }
  // One bouncing line must not delay a stable neighbor.
  bus.gpio[0]=3;
  heltec::pollContacts(bus,inputs,now);
  bus.gpio[0]=2;
  heltec::pollContacts(bus,inputs,now+30);
  heltec::pollContacts(bus,inputs,now+55);
  assert(inputs.settled==253);
  for(bool *fault:{&bus.fail,&bus.output,&bus.shortRead}){
    now+=100;
    *fault=true;
    heltec::pollContacts(bus,inputs,now);
    assert(!inputs.valid(now));
    StaticJsonDocument<512> d;
    inputs.report(d.to<JsonObject>(),now);
    assert(!d["ok"].as<bool>() && d["mask"].isNull() && d["di"].size()==8 && d["di"][0].isNull());
    *fault=false;
    heltec::pollContacts(bus,inputs,now+10);
    assert(!inputs.valid(now+10));
    heltec::pollContacts(bus,inputs,now+80);
    assert(inputs.valid(now+80));
  }
  assert(!inputs.valid(now+500));
  std::cout<<"All 256 input patterns, debounce, I2C failures and recovery passed.\n";
}
int main(){
  feedback();
  Config cfg;
  assert(cfg.load() && !cfg.bms && cfg.vrx==4 && cfg.vtx==5 && cfg.plant.oled);
  DynamicJsonDocument doc(8192);
  cfg.write(doc.to<JsonObject>());
  assert(doc["heltec"]==true && !doc.containsKey("admin") && !doc.containsKey("apKey"));
  doc["bms"]=true;
  auto ok=[&]{Config test=cfg;return test.read(doc.as<JsonObject>());};
  assert(!ok());
  for(auto m:{"00:00:00:00:00:00","zz:00:00:00:00:01","ff:ff:ff:ff:ff:ff","00:00"}) {
    doc["bleMac"]=m;assert(!ok());
  }
  doc["bleMac"]="02:00:00:00:00:01";doc["bleType"]=1;
  assert(ok());
  doc["bleType"]=2;assert(!ok());doc["bleType"]=0;
  for(auto key:{"remote","bmsWrite","veWrite","relayWrite"}){
    doc[key]=true;assert(!ok());doc[key]=false;
  }
  for(auto key:{"vrx","vtx","brx","btx","relayMode","limitCap"}){
    int prev=doc[key];doc[key]=1;assert(!ok());doc[key]=prev;
  }
  for(auto key:{"heater","probes","meters","fram","rtc","modbus"}){
    doc["plant"][key]=1;assert(!ok());doc["plant"][key]=0;
  }
  assert(ok() && !cfg.inputs);
  doc["inputs"]="yes";assert(!ok());
  doc["inputs"]=true;assert(ok());
  Config newcfg=cfg;
  assert(newcfg.read(doc.as<JsonObject>()) && newcfg.store());
  Config restored;
  assert(restored.load() && restored.inputs && restored.bms && !strcmp(restored.bleMac,"02:00:00:00:00:01"));
  Acquisition bus;
  using namespace heltec;
  Receiver r;
  auto status=reply(3,27),cells=reply(4,8);
  const Read a(false),b(true);
  assert(!memcmp(a.bytes,"\xdd\xa5\x03\0\xff\xfd\x77",7));
  assert(!memcmp(b.bytes,"\xdd\xa5\x04\0\xff\xfc\x77",7));
  clockMs=0xfffffff0ull;
  for(size_t i=1;i<status.size();++i){
    r.arm(a,clockMs);
    assert(!r.feed(status.data(),i,clockMs));
    clockMs+=40;
    assert(r.feed(status.data()+i,status.size()-i,clockMs));
  }
  r.arm(b,clockMs);
  assert(!r.feed(status.data(),status.size(),clockMs));
  for(auto byte:cells)r.feed(&byte,1,clockMs);
  r.sample.apply(bus);
  assert(bus.bmsOK() && bus.pack.soc==73 && bus.pack.a==-2 && bus.pack.protect==32);
  assert(bus.pack.temps[0]==-1 && bus.pack.count==4 && bus.pack.mv[0]==3272);
  air::Channel channel;
  assert(!channel.valid() && !channel.parse("MESH-US 1 short"));
  std::string nonkey(64,'0');
  assert(!channel.parse(("MESH-US 1 "+nonkey).c_str()));
  nonkey[3]='1';
  for(auto prefix:{"MESH-US 0 ","MESH-US 105 ","MESH-US -1 ","MESH-US 0001 ","MESH-RX 1 "})
    assert(!channel.parse((prefix+nonkey).c_str()));
  assert(channel.parse(("MESH-US 104 "+nonkey).c_str()) && channel.slot==104);
  air::Report report;
  air::Pace pace;
  bus.samples[0]={53.25,clockMs,0};bus.samples[1]={330.0,clockMs,0};
  report.fill(bus,clockMs);
  assert(strstr(report.text,"73%") && strstr(report.text,"BMS 0020") && strstr(report.text,"330W"));
  assert(pace.due(report,clockMs) && !pace.due(report,clockMs+1000));
  assert(!pace.due(report,clockMs+900000)); // expired
  report.at+=119999;
  assert(!pace.due(report,report.at));
  report.flags=0;
  assert(!pace.due(report,report.at) && pace.due(report,report.at+1));
  report.at+=900001;
  assert(pace.due(report,report.at));
  auto corrupt=status;corrupt[8]++;
  for(auto bad:{corrupt,reply(3,27,false),reply(4,10)}){
    r.arm(bad[1]==4?b:a,clockMs);
    assert(!r.feed(bad.data(),bad.size(),clockMs));
    assert(r.expire(clockMs+1400));
    assert(!r.feed(status.data(),status.size(),clockMs+1500));
  }
  r.arm(a,clockMs);assert(!r.feed(status.data(),status.size(),clockMs-3));
  clockMs+=6001;assert(!bus.bmsOK());
  clockMs+=4000;
  report.fill(bus,clockMs);
  assert(!report.text[0]);
  r.reset();r.sample.apply(bus);assert(!bus.lastBasic && !bus.cellsAt && !bus.pack.v);
  for(int i=0;i<5000;i++){
    clockMs+=500;
    bus.tick(true,true);
    assert(Serial1.sent.empty());
    auto s=Serial2.sent;
    assert(s.empty() || s==":154\n" || s==":451\n" || s.substr(0,2)==":7");
  }
  std::cout<<"Heltec read-only config, fragmented BLE frames, expiry, disconnect, rollover and Victron polling passed.\n";
}
