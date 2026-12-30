#pragma once
#include <ArduinoJson.h>
#include <stdint.h>
#include <string.h>

namespace sunrail {
// Station only. Never apply a LAN setting to the recovery AP.
struct StationIPv4 {
  char ip[16]{}, mask[16]{}, gateway[16]{}, dns[16]{}, dns2[16]{};

  bool fixed() const { return ip[0] != 0; }
  bool same(const StationIPv4 &v) const {
    return !strcmp(ip,v.ip) && !strcmp(mask,v.mask) && !strcmp(gateway,v.gateway)
        && !strcmp(dns,v.dns) && !strcmp(dns2,v.dns2);
  }
  void write(JsonObject o) const {
    o["ipMode"] = fixed() ? "static" : "dhcp";
    if (!fixed()) return;
    o["lanIp"]=ip; o["lanMask"]=mask; o["lanGateway"]=gateway;
    o["lanDns"]=dns; o["lanDns2"]=dns2;
  }
  // Strict dotted decimal. Keep the high octet first for subnet comparisons.
  static bool parse(const char *p, uint32_t &v) {
    v=0;
    for (int n=0; n<4; ++n) {
      const char *start=p;
      unsigned octet=0;
      while (*p>='0' && *p<='9') {
        octet=octet*10+(*p++-'0');
        if (p-start>3 || octet>255) return false;
      }
      if (p==start || (p-start>1 && *start=='0')) return false;
      v=(v<<8)|octet;
      if (n<3 && *p++!='.') return false;
    }
    return !*p;
  }
  static bool unicast(uint32_t v) {
    const unsigned first = v >> 24;
    return first && first!=127 && first<224;
  }
  static bool get(JsonObject o,const char *key,char (&out)[16],uint32_t &v,bool optional=false) {
    if (optional && !o.containsKey(key)) return true;
    if (!o[key].is<const char *>()) return false;
    JsonString s=o[key].as<JsonString>();
    if (s.size()>15 || strlen(s.c_str())!=s.size()) return false;
    if (optional && !s.size()) return true;
    if (!parse(s.c_str(),v)) return false;
    memcpy(out,s.c_str(),s.size()+1);
    return true;
  }
  // nullptr means a valid edit. Older records omit all six keys.
  const char *read(JsonObject o) {
    if (!o.containsKey("ipMode") || o["ipMode"]=="dhcp") {
      for (auto k:{"lanIp","lanMask","lanGateway","lanDns","lanDns2"})
        if (o.containsKey(k)) return "Choose Static IPv4 before providing an address.";
      if (o.containsKey("ipMode")) *this=StationIPv4{};
      return nullptr;
    }
    if (o["ipMode"]!="static") return "Choose DHCP or Static IPv4.";
    StationIPv4 next;
    uint32_t a=0,m=0,g=0,d=0,b=0;
    if (!get(o,"lanIp",next.ip,a) || !unicast(a) || a==0xc0a80401u)
      return "Choose a unicast IPv4 address other than the setup IP.";
    if (!get(o,"lanMask",next.mask,m) || m<0xff000000u || ~m<3 || ((~m+1u)&~m))
      return "Use a contiguous subnet mask from /8 to /30.";
    const uint32_t network=a&m, broadcast=a|~m;
    if (a==network || a==broadcast) return "Choose a host address, not the network or broadcast address.";
    if (!get(o,"lanGateway",next.gateway,g) || !unicast(g) || g==a || g<=network || g>=broadcast)
      return "Gateway must be a different host on the same subnet.";
    auto resolver=[&](uint32_t v) {
      return unicast(v) && v!=a && v!=network && v!=broadcast;
    };
    if (!get(o,"lanDns",next.dns,d) || !resolver(d) ||
        !get(o,"lanDns2",next.dns2,b,true) || (*next.dns2 && (!resolver(b) || b==d)))
      return "Enter a DNS server and optionally a different secondary DNS server.";
    *this=next;
    return nullptr;
  }
  template<class Address> static Address address(const char *s) {
    uint32_t v=0;
    if (*s) parse(s,v); // read() validated every stored address
    return Address(uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v));
  }
  template<class Address, class Radio>
  bool apply(Radio &radio) const {
    // Saves reboot. The fresh station uses DHCP unless explicitly configured.
    return !fixed() || radio.config(address<Address>(ip),address<Address>(gateway),
         address<Address>(mask),address<Address>(dns),address<Address>(dns2));
  }
};
}
