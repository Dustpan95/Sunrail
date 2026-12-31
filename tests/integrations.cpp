#include "Acquisition.h"
#include "Discovery.h"
#include "InstantReadout.h"
#include "heltec/Battery.h"
#include <openssl/evp.h>
#include <cassert>
#include <iostream>
#include <set>
#include <vector>

using Bytes=std::vector<uint8_t>;
static Bytes reply(uint8_t cmd,Bytes data){
  Bytes wire{0xdd,cmd,0,(uint8_t)data.size()};
  wire.insert(wire.end(),data.begin(),data.end());
  uint16_t sum=0;
  for(size_t i=2;i<wire.size();i++)sum-=wire[i];
  wire.push_back(sum>>8);wire.push_back(sum);wire.push_back(0x77);
  return wire;
}
static void jbd(){
  heltec::Receiver rx;
  rx.fourOnly=false;
  const heltec::Read status(false),cells(true);
  assert(!memcmp(status.bytes,"\xdd\xa5\x03\0\xff\xfd\x77",7));
  assert(!memcmp(cells.bytes,"\xdd\xa5\x04\0\xff\xfc\x77",7));
  Bytes body(23);
  body[0]=10;body[1]=40;body[19]=80;body[20]=3;body[21]=8;
  auto basic=reply(3,body);
  for(size_t i=1;i<basic.size();++i){
    rx.arm(status,100);
    assert(!rx.feed(basic.data(),i,110));
    assert(rx.feed(basic.data()+i,basic.size()-i,120));
    assert(rx.sample.pack.series==8 && rx.sample.pack.soc==80);
  }
  rx.arm(cells,150);
  auto wrong=reply(4,Bytes(8,1));
  assert(!rx.feed(wrong.data(),wrong.size(),155));
  auto good=reply(4,Bytes(16,1));
  assert(rx.feed(good.data(),good.size(),160));
  rx.arm(status,200);basic[9]^=1;
  assert(!rx.feed(basic.data(),basic.size(),220));
  assert(rx.expire(1600));rx.reset();assert(!rx.sample.basic&&!rx.sample.cells);
}
static bool decrypt(const uint8_t *key,uint8_t *iv,const uint8_t *in,uint8_t *out){
  auto c=EVP_CIPHER_CTX_new();
  int n=0;
  bool ok=EVP_DecryptInit_ex(c,EVP_aes_128_ctr(),nullptr,key,iv)==1&&
    EVP_DecryptUpdate(c,out,&n,in,12)==1&&n==12;
  EVP_CIPHER_CTX_free(c);return ok;
}
static void victron(){
  // Public interoperability fixture from keshavdv/victron-ble tests/test_solar_charger.py
  uint8_t data[]={0xe1,2,0x10,2,0x42,0xa0,1,0x62,7,0xad,0xce,0xb3,0x7b,0x60,0x5d,0x7e,0x0e,0xe2,0x1b,0x24,0xdf,0x5c};
  uint8_t key[]={0xad,0xec,0xcb,0x94,0x73,0x95,0x80,0x1a,0x4d,0xd4,0x5a,0x2e,0xaa,0x44,0xbf,0x17};
  integrations::Solar s;
  for(size_t i=0;i<sizeof data;++i)assert(!s.parse(data,i,10,key,decrypt));
  for(int i:{0,1,2,6,9}){
    data[i]^=1;assert(!s.parse(data,sizeof data,10,key,decrypt));data[i]^=1;
  }
  assert(s.parse(data,sizeof data,100,key,decrypt));
  assert(!s.parse(data,sizeof data,110,key,decrypt)&&s.at==100);
  DynamicJsonDocument d(1024);
  s.report(d.to<JsonObject>(),250);
  assert(d["ok"]==true&&d["stage"]==4&&d["pv_w"]==19&&d["error"]==0);
  assert(d["out_v"]==13.88&&d["out_a"]==1.4&&d["today_kwh"]==.03);
  s.report(d.to<JsonObject>(),20100);
  assert(d["ok"]==false&&!d.containsKey("pv_w"));
}
int main(int argc,char **){
  victron();jbd();
  Config cfg;
  assert(!cfg.haDiscovery&&!cfg.radios());
  strcpy(cfg.apKey,"123456789abc");strcpy(cfg.admin,"123456789abcdef");
  DynamicJsonDocument doc(8192);
  cfg.write(doc.to<JsonObject>());
  doc["haDiscovery"]=true;
  auto valid=[&](){Config temp=cfg;return temp.read(doc.as<JsonObject>());};
  assert(!valid());doc["host"]="broker.test";
  assert(valid());doc["haDiscovery"]=1;assert(!valid());doc["haDiscovery"]=true;
  doc["radioMode"]=4;assert(!valid());
  doc["radioMode"]=1;
  assert(valid()==bool(integrations::capabilities&2));
  doc["radioMode"]=2;
  assert(valid()==bool(integrations::capabilities&4));
  doc["radioMode"]=3;
  assert(valid()==bool(integrations::capabilities&8));
  doc["radioMode"]=0;
  doc["vicBle"]=true;doc["vicAddr"]="12:34:56:AB:CD:EF";
  assert(!valid());doc["vicKey"]="xyz";assert(!valid());
  doc["vicKey"]="0123456789abcdef0123456789abcdef";
#ifdef SUNRAIL_BLE
  assert(valid());doc["jbdBle"]=true;assert(!valid());
  doc["jbdAddr"]="01:23:45:67:89:AB";assert(valid());
  doc["radioMode"]=1;assert(!valid());doc["radioMode"]=0;
#else
  assert(!valid());doc["vicBle"]=false;doc.remove("vicKey");doc.remove("vicAddr");
#endif
  Config edited=cfg;
  assert(edited.read(doc.as<JsonObject>())&&edited.store());
  Config reboot;
  assert(reboot.load(true)&&reboot.haDiscovery&&reboot.jbdBle==edited.jbdBle);
  reboot.write(doc.to<JsonObject>());
  assert(!doc.containsKey("vicKey")&&!doc.containsKey("admin"));
#ifdef SUNRAIL_BLE
  assert(doc["vicKeySet"]==true);
  doc["vicAddr"]="aa:aa:aa:aa:aa:aa";
  Config bad=reboot;assert(!bad.read(doc.as<JsonObject>()));
  reboot.write(doc.to<JsonObject>());
#endif
  std::set<String> ids;
  for(size_t i=0;i<integrations::count;++i){
    assert(integrations::announce(reboot,"sunrail-abc123",i,[&](const char* topic,const char* data){
      if(!*data)return true;
      assert(strlen(data)+strlen(topic)<3000);
      DynamicJsonDocument d(4096);
      assert(!deserializeJson(d,data));
      assert(ids.insert(d["unique_id"].as<String>()).second);
      assert(d["device"]["identifiers"][0]=="sunrail-abc123"&&d["availability"].size()==2);
      assert(d["availability"][1]["topic"]==d["state_topic"]&&!d.containsKey("command_topic"));
      assert(!strstr(data,"0123456789abcdef"));
      if(argc>1)std::cout<<topic<<" "<<data<<"\n";
      return true;
    }));
  }
  assert(ids.size()==11u+(cfg.bms?4u:0u)+(edited.jbdBle?10u:0u));
  doc["haDiscovery"]=false;
  Config off=reboot;assert(off.read(doc.as<JsonObject>())&&off.haRetire);
  for(size_t i=0;i<integrations::count;++i)
    assert(integrations::announce(off,"sunrail-abc123",i,[](const char*,const char* payload){return !*payload;}));
  if(argc==1)std::cout<<"Discovery, config, BLE protocol fixtures and expiry passed\n";
}
