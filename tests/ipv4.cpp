#include "Config.h"
#include "Provisioning.h"
#include <cassert>
#include <iostream>
struct Address {
  uint32_t n;
  Address(uint8_t a,uint8_t b,uint8_t c,uint8_t d)
    : n((uint32_t(a)<<24)|(uint32_t(b)<<16)|(uint32_t(c)<<8)|d) {}
};
struct Radio {
  int calls=0;
  bool success=true;
  uint32_t secondary=0;
  bool config(Address ip, Address gw, Address mask, Address dns, Address dns2) {
    ++calls;
    assert(ip.n==0x0a14072a && gw.n==0x0a140601 && mask.n==0xfffffe00);
    assert(dns.n==0x0a140610 && dns2.n==secondary);
    return success;
  }
};
int main() {
  using sunrail::StationIPv4;
  Config c;
  assert(c.load());
  strcpy(c.ssid,"bench");
  strcpy(c.wifiKey,"example-fixture");
  strcpy(c.host,"broker.invalid");
  strcpy(c.secret,"fixture-only");
  assert(c.store());
  // rc2 records have no IP keys. Trial boot leaves credentials and NVS intact.
  unsigned before=writes;
  Config old;
  assert(old.load(true) && !old.lan.fixed() && writes==before);
  Radio radio;
  assert(old.lan.apply<Address>(radio) && !radio.calls);
  DynamicJsonDocument doc(8192);
  old.write(doc.to<JsonObject>());
  assert(doc["ipMode"]=="dhcp" && !doc.containsKey("wifiKey") && !doc.containsKey("secret"));
  String payload;
  serializeJson(doc,payload);assert(!deserializeJson(doc,payload));
  auto o=doc.as<JsonObject>();
  o["ipMode"]="static";
  o["lanIp"]="10.20.7.42";o["lanMask"]="255.255.254.0";o["lanGateway"]="10.20.6.1";
  o["lanDns"]="10.20.6.16";o["lanDns2"]="10.20.6.17";
  Config changed=old;
  assert(changed.read(o) && changed.lan.fixed() && changed.destinationOK(old,o));
  assert(changed.store());
  before=writes;
  Config loaded;
  assert(loaded.load(true) && writes==before && loaded.lan.same(changed.lan));
  assert(!strcmp(loaded.wifiKey,old.wifiKey) && !strcmp(loaded.admin,old.admin) &&
         !strcmp(loaded.apKey,old.apKey) && !strcmp(loaded.secret,old.secret));
  radio.secondary=0x0a140611;
  assert(loaded.lan.apply<Address>(radio) && radio.calls==1);
  o.remove("lanDns2"); radio.secondary=0;
  assert(loaded.read(o) && loaded.lan.apply<Address>(radio) && radio.calls==2);
  radio.success=false;
  sunrail::Provisioning p;
  auto failed=p.step(0,loaded.lan.apply<Address>(radio),false,false,false);
  assert(failed.startAP && !failed.reconnect);
  auto reject=[&](const char *k,const char *s) {
    auto original=o[k].as<const char *>();
    o[k]=s;
    Config editing=old;
    const char *error=nullptr;
    assert(!editing.read(o,&error) && error && writes==before);
    if (original) o[k]=original;else o.remove(k);
  };
  for(auto v:{"","0.0.0.0","127.0.0.1","224.0.0.1","255.255.255.255","192.168.4.1",
              "10.20.7", "10.20.7.1.","10.20.7.001","10.20.7.256","10.20.7.-1","10.20.7.2 ",
              "10.20.6.0","10.20.7.255","10.20.6.1"}) reject("lanIp",v);
  for(auto v:{"0.0.0.0","255.0.255.0","255.255.255.254","255.255.255.255","/24"}) reject("lanMask",v);
  for(auto v:{"10.20.8.1","10.20.6.0","10.20.7.255","10.20.7.42","0.0.0.0"}) reject("lanGateway",v);
  for(auto v:{"","localhost","10.20.7.42","10.20.7.255","127.0.0.1"}) reject("lanDns",v);
  reject("lanDns2","10.20.6.16");reject("ipMode","manual");reject("ssid","");
  for(auto k:{"lanIp","lanMask","lanGateway","lanDns","ipMode"}) {
    auto value=o[k].as<const char *>();
    o.remove(k);assert(!changed.read(o));o[k]=true;assert(!changed.read(o));o[k]=value;
  }
  o["lanDns2"]="10.20.6.17";
  assert(changed.read(o));
  for(auto k:{"lanIp","lanMask","lanGateway","lanDns","lanDns2","ipMode"})o.remove(k);
  assert(changed.read(o) && changed.lan.fixed());
  o["ipMode"]="dhcp";
  assert(changed.read(o) && !changed.lan.fixed() && changed.store());
  assert(loaded.load() && !loaded.lan.fixed() && !strcmp(loaded.secret,old.secret));
  assert(loaded.lan.apply<Address>(radio) && radio.calls==3);
  std::cout<<sunrail::Profile<<" DHCP migration, static save and reload, DNS, validation, recovery and DHCP restore passed.\n";
}
