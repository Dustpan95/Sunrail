#include "CommandGate.h"
#include <cassert>
#include <iostream>
using std::string;

string packet(int cmd, std::initializer_list<int> data) {
  string out = ":" + std::to_string(cmd);
  int check = 0x55 - cmd;
  char text[3];
  for (int b : data) {
    snprintf(text, sizeof text, "%02X", unsigned(b));
    out += text;
    check -= b;
  }
  snprintf(text, sizeof text, "%02X", unsigned(check & 255));
  return out + text + "\n";
}
const auto identity = packet(1,{0,0x56,0xa0,255});
const auto ping = packet(5,{0x74,0x41});
const auto mask = packet(7,{2,2,0,2,0,0,0});
const auto on = packet(7,{0,2,0,1});
const auto off = packet(7,{0,2,0,4});
const auto idle = packet(7,{1,2,0,0});
const auto bulk = packet(7,{1,2,0,3});
const auto softOff = packet(7,{7,2,0,4,0,0,0});
const auto healthy = packet(7,{0xda,0xed,0,0});
const string setOn = ":8000200014A\n", setOff = ":80002000447\n";

struct Rig {
  Acquisition a;
  ChargerControl &c = a.control;
  int writes = 0;
  Rig() {
    Serial1 = Serial2 = FakePort{};
    clockMs = (1ULL<<32) - 230;
    for (int i : {0,1,3,4}) {
      a.samples[i].flag = 0;
      a.samples[i].at = clockMs;
    }
    a.lastBasic = clockMs;
    a.pack.fets = 3;
  }
  string tick(string response = "", bool armed = true, int delay = 70) {
    clockMs += delay;
    Serial2.sent.clear();
    Serial2.input(response);
    a.tick(true, armed);
    if (Serial2.sent.substr(0,2) == ":8") {
      assert(Serial2.sent == setOn || Serial2.sent == setOff ||
             Serial2.sent == packet(8,{240,237,0,44,1}));
      writes++;
    }
    assert(Serial1.sent.empty() || uint8_t(Serial1.sent[1]) == 0xa5);
    return Serial2.sent;
  }
  void start(bool enable) {
    assert(c.start(enable,clockMs));
    assert(!c.start(!enable,clockMs));
    assert(tick() == ":451\n");
  }
  void preflight(bool enable) {
    start(enable);
    assert(tick(identity)==":154\n");
    assert(tick(ping)==":70202004A\n");
    assert(tick(mask)==":70002004C\n");
    assert(tick(enable ? off : on)==":70102004B\n");
  }
  void send(bool enable) {
    preflight(enable);
    if (enable) {
      assert(tick(idle)==":7DAED0087\n");
      assert(tick(healthy)==":707020045\n");
    }
    assert(tick(enable ? softOff : bulk)==(enable ? setOn : setOff));
    assert(c.written && c.busy() && writes==1);
  }
};
void limitTest() {
  for (int scenario=0;scenario<10;++scenario) {
    Rig r;
    r.a.pack.series=4;
    assert(!r.c.startLimit(30,0,clockMs));
    assert(!r.c.startLimit(30,29,clockMs));
    assert(r.c.startLimit(30,30,clockMs));
    assert(r.tick()==":451\n");
    r.tick(identity); r.tick(ping); r.tick(mask); r.tick(on);
    r.tick(scenario==1 ? packet(7,{1,2,0,7}) : bulk);
    if(r.c.busy()) r.tick(scenario==2 ? packet(7,{218,237,0,17}) : healthy);
    if(r.c.busy()) r.tick(packet(7,{14,32,0,scenario==3 ? 1:0}));
    if(scenario==4) r.a.pack.protect=1;
    const auto wanted=packet(7,{240,237,0,44,1});
    const auto before=packet(7,{240,237,0,150,0});
    if(r.c.busy()) r.tick(scenario==5?wanted:scenario==6?packet(7,{240,237,0,0}):before);
    if (scenario>=1 && scenario<=6) {
      assert(!r.c.busy() && !r.writes && r.c.verified==(scenario==5));
      continue;
    }
    assert(r.c.written && r.writes==1);
    if(scenario==7) r.tick("",true,351);
    else r.tick(packet(8,{240,237,0,scenario==8?43:44,1}));
    if(r.c.busy()) r.tick(scenario==9?before:wanted);
    assert(!r.c.busy() && r.c.verified==(scenario==0) && r.writes==1);
    DynamicJsonDocument doc(4608);
    r.a.live(doc.to<JsonObject>());
    if(!scenario) assert(doc["limit_a"]==30);
    if(scenario==7 || scenario==8) assert(doc["limit_a"].isNull());
    if(scenario==9) assert(doc["limit_a"]==15);
  }
  std::cout<<"Current limit: write, no-op, preflight, permission, timeout and mismatched replies passed.\n";
}
void gateTest() {
  limitTest();
  Rig r;
  CommandGate gate;
  auto post = [&](const char *body, bool local=true) {
    return gate.submit(r.a,local,true,body,strlen(body));
  };
  const char *valid = R"({"enable":true,"challenge":3012345678})";
  assert(!gate.issue(r.c,false,123));
  assert(post(valid)==409);
  assert(gate.issue(r.c,true,3012345678u)==3012345678u);
  assert(post(valid,false)==403);
  assert(post(R"({"enable":"false","challenge":3012345678})")==400);
  assert(post(R"({"enable":1,"challenge":3012345678})")==400);
  assert(post(R"({"enable":true,"challenge":3012345678,"raw":8})")==400);
  assert(post(R"({"enable":true,"challenge":123})")==409);
  r.a.pack.protect = 1;
  assert(post(valid)==409);
  r.a.pack.protect = 0;
  assert(post(valid)==202 && r.c.busy());
  assert(!gate.issue(r.c,true,4321));
  r.c.cancel();
  assert(!gate.issue(r.c,true,4321));
  clockMs+=5000;
  assert(post(valid)==409);
  assert(gate.issue(r.c,true,123)==123);
  clockMs+=30000;
  r.a.lastBasic=clockMs;
  for (auto &s:r.a.samples) s.at=clockMs;
  assert(post(R"({"enable":true,"challenge":123})")==409);
  assert(!r.c.busy());
  std::cout << "Command gate passed: local access, types, battery, cooldown, replay and expiry.\n";
}
int main() {
  gateTest();
  assert(packet(8,{0,2,0,1})==setOn && packet(8,{0,2,0,4})==setOff);
  for (bool enable : {true,false}) {
    Rig r;
    r.send(enable);
    assert(r.tick(packet(10,{0,2,0,4})).empty() && r.c.busy());
    assert(r.tick(enable ? setOn : setOff)==":70002004C\n");
    r.tick(enable ? on : off);
    assert(!r.c.busy() && strstr(r.c.status,"Verified"));
    DynamicJsonDocument d(8192);
    r.a.live(d.to<JsonObject>());
    assert(d["mode"] == (enable ? 1 : 4));
    assert(!r.c.start(enable, clockMs));
    for (int i=0;i<100;i++) r.tick();
    assert(r.writes==1);
  }
  for (int i=0;i<15;i++) {
    Rig r;
    r.start(true);
    if (i==0) r.tick(identity,false);
    else if (i==1) r.tick(packet(1,{0,0x57,0xa0,255}));
    else if (i==2) r.tick(identity,true,350);
    else {
      r.tick(identity);
      if (i==3) r.tick(packet(5,{0x16,0x41}));
      else {
        r.tick(ping);
        if (i==4) r.tick(packet(7,{2,2,0,0,0,0,0}));
        else {
          r.tick(mask);
          if (i==5) r.tick(on);
          else {
            r.tick(off);
            if (i==6) r.tick(packet(7,{1,2,0,252}));
            else {
              r.tick(idle);
              if (i==7) r.a.pack.protect=1;
              if (i==8) r.a.pack.fets=2;
              if (i==9) r.a.lastBasic=0;
              if (i==10) r.a.samples[0].flag=-3;
              r.tick(i==11 ? packet(7,{0xda,0xed,0,17}) : healthy);
              r.tick(i==13 ? packet(7,{7,2,0,64,0,0,0}) :
                     i==14 ? packet(7,{7,2,0,0,2,0,0}) : softOff, i!=12);
            }
          }
        }
      }
    }
    assert(!r.c.busy() && !r.writes);
  }
  for (int i=0;i<6;i++) {
    Rig r;
    r.send(false);
    if (i==0) r.tick("",true,351);
    if (i==1) r.tick(packet(8,{0,2,2,4}));
    if (i==2) r.tick(setOn);
    if (i==3) { r.tick(setOff); r.tick(on); }
    if (i==4) { r.tick(setOff); r.tick(off,false); }
    if (i==5) { r.tick(":80002000446\n"); r.tick("",true,350); }
    assert(!r.c.busy() && !strstr(r.c.status,"Verified"));
    for (int j=0;j<100;j++) r.tick(setOff);
    assert(r.writes==1);
  }
  Rig r;
  r.tick();
  assert(r.a.waiting && r.c.start(false,clockMs));
  assert(r.tick().empty());
  assert(r.tick(packet(7,{0xbb,0xed,0,0,0}))==":451\n");
  r.tick("",true,3001);
  assert(!r.c.busy() && !r.writes);
  std::cout << "Charger transactions passed: both modes, rollover, 15 preflight blocks, "
               "6 unverified outcomes, no replay and polling arbitration.\n";
}
