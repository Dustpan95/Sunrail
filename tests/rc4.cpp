#include "Config.h"
#include "Acquisition.h"
#include <cassert>
#include <iostream>
static String frame(String s) {
  s+="\r\nChecksum\t";
  uint8_t sum=0;
  for(uint8_t c:s) sum+=c;
  s+=char(-sum);
  return s;
}
int main(){
  DynamicJsonDocument j(8192);
  Config c;
  strcpy(c.ssid,"fixture");strcpy(c.wifiKey,"example123");
  strcpy(c.admin,"fixtureadmin");strcpy(c.apKey,"fixture12345");
  c.write(j.to<JsonObject>(),true);
  j.remove("veDuplex"); j["vrx"]=20; j["vtx"]=21;
  j["ipMode"]="static"; j["lanIp"]="10.20.7.42"; j["lanGateway"]="10.20.6.1";
  j["lanMask"]="255.255.254.0"; j["lanDns"]="10.20.6.16"; j["lanDns2"]="10.20.6.17";
  serializeJson(j,c6Record);
  const auto old=c6Record;
  Config next;
  assert(next.load(true) && next.vrx==18 && next.vtx==19 && !next.veDuplex);
  assert(old==c6Record && !writes && next.lan.fixed());
  assert(!strcmp(next.lan.ip,"10.20.7.42") && !strcmp(next.lan.dns2,"10.20.6.17"));
  for(bool mode:{true,false}){
    next.write(j.to<JsonObject>());
    j["veDuplex"]=mode;
    // ArduinoJson can reference the source Config strings until the edit is read.
    Config edited=next;
    assert(edited.read(j.as<JsonObject>()) && edited.store());
    Config reboot;
    assert(reboot.load() && reboot.lan.same(next.lan) && reboot.veDuplex==mode);
    assert(!strcmp(reboot.wifiKey,"example123"));
    next=reboot;
  }
  Acquisition a;
  const String good=frame("\r\nPID\t0xA056\r\nFW\t164\r\nV\t13567\r\nI\t5500\r\nVPV\t22500\r\nPPV\t81\r\nCS\t3\r\nERR\t0\r\nMPPT\t2\r\nH20\t43");
  auto read=[&](String s){ Serial1.input(s);clockMs+=100;a.tick(false,true); };
  auto bad=good;bad.back()^=1;
  read(bad);assert(!a.veOK() && !a.ve.frames);
  read(good.substr(0,good.size()-1));assert(!a.veOK());
  read(good.substr(good.size()-1));
  assert(a.veOK()&&a.ve.frames==1&&a.product==0xa056&&a.firmware==0x164);
  assert(a.samples[0].value==22.5 && a.samples[1].value==81);
  assert(a.samples[3].value==13.567 && a.samples[4].value==5.5 && a.samples[11].value==.43);
  for(int i=0;i<256;i++) {
    String s="\r\nV\t12345\r\nPAD\t";
    const auto base=frame(s);
    unsigned extra=(uint8_t(base.back())-i)&255;
    // Printable padding can realize every possible checksum byte.
    // Avoid ':' (the start of an interleaved HEX message).
    unsigned remaining=extra+512;
    for(unsigned chunks=(remaining+109)/110;chunks;--chunks){
      unsigned ch=remaining/chunks;
      s+=char(ch);
      remaining-=ch;
    }
    s=frame(s);assert(uint8_t(s.back())==i);read(s);
  }
  clockMs+=9000;read(bad);
  assert(!a.veOK()&&a.ve.frames==257&&Serial1.sent.empty()&&!a.waiting&&!a.ve.timeouts);
  read(good);assert(a.veOK()&&Serial1.sent.empty());
  Acquisition twoWay;twoWay.receiveOnly=false;
  twoWay.tick(false,false);
  assert(!Serial1.sent.empty() && Serial2.sent.empty());
  std::cout<<"Static migration, mode saves, passive TEXT and HEX poll passed.\n";
}