#include "Remote.h"
#include <cassert>
#include <iostream>
#include <vector>
#include <iomanip>
using std::string;
using std::vector;

string packet(uint8_t cmd, vector<uint8_t> payload) {
  string s;
  uint16_t check = 0 - payload.size();
  for (int a : {0xdd,int(cmd),0,int(payload.size())}) s+=char(a);
  for (auto a:payload) { s+=char(a); check-=a; }
  s+=char(check>>8); s+=char(check); s+=char(0x77);
  return s;
}
string status(int fets,int protect=0,int cells=4) {
  vector<uint8_t> p(23);
  p[20]=fets; p[17]=protect; p[21]=cells;
  return packet(3,p);
}
const string model = "JBD-SP04S020-L4S-120A";
const string identity = packet(5,{model.begin(),model.end()});
void batteryTest() {
  for (int bits=0; bits<4; ++bits)
    for (int bit:{1,2}) {
      Serial1 = FakePort{};
      Acquisition bus;
      clockMs=(1ULL<<32)-120;
      assert(bus.fet.start(bit,!(bits&bit),clockMs));
      auto cycle=[&](const string &s,int delay=55) {
        clockMs+=delay;
        Serial1.sent.clear();
        Serial1.input(s);
        bus.tick(true,true);
        return Serial1.sent;
      };
      assert(cycle("")==string("\xdd\xa5\x05\0\xff\xfb\x77",7));
      assert(cycle(identity)==string("\xdd\xa5\x03\0\xff\xfd\x77",7));
      int target = bits ^ bit, inhibit=target^3;
      auto out=cycle(status(bits));
      assert(out.size()==9 && uint8_t(out[1])==0x5a && uint8_t(out[2])==0xe1);
      assert(out[4]==0 && out[5]==inhibit && uint8_t(out[7])==0x1d-inhibit);
      if (inhibit==2) assert(out==string("\xdd\x5a\xe1\x02\x00\x02\xff\x1b\x77",9));
      assert(!bus.bmsOK());
      assert(cycle(status(target)).empty() && bus.fet.busy());
      assert(cycle(packet(0xe1,{}),300)==string("\xdd\xa5\x03\0\xff\xfd\x77",7));
      cycle(status(target));
      assert(bus.fet.verified && !bus.writing() && bus.pack.fets==target && bus.bmsOK());
      assert(!bus.fet.start(bit,false,clockMs));
    }
  for (int test=0; test<10; ++test) {
    Acquisition bus;
    Serial1=FakePort{};
    assert(bus.fet.start(2,false,clockMs));
    bus.tick(true,true);
    Serial1.input(test==0 ? packet(5,{'S','P','0','4','S','0','2','0','9'}) : identity);
    clockMs+=50;
    bus.tick(true,true);
    Serial1.input(status(test==1 ? 1 : 3,test==2,test==3 ? 8:4));
    clockMs+=test==4 ? 700:50;
    bus.tick(true,test!=5);
    if (test<6) {
      assert(!bus.writing() && !bus.fet.written);
      continue;
    }
    assert(bus.fet.written);
    clockMs+=310;
    bus.tick(true,test!=6);
    if (test==7) Serial1.input(status(3));
    if (test==8) Serial1.input(status(1,1));
    clockMs+=test==9 ? 700:50;
    bus.tick(true,true);
    assert(!bus.fet.verified && !bus.writing());
    for(int i=0;i<10;++i) {
      Serial1.sent.clear(); clockMs+=650; bus.tick(true,true);
      assert(Serial1.sent.empty() || uint8_t(Serial1.sent[1])==0xa5);
    }
  }
  std::cout<<"JBD passed: 8 transitions, 10 guarded or unverified outcomes, rollover and no replay.\n";
}
static bool high=false, timerOK=true;
static unsigned ms;
static Relay relay;
void setupRelayTest() {
  relay.ready=true;
  relay.drive=[](bool a){high=a;};
  relay.oneShot=[](unsigned n){ms=n; return timerOK;};
}
void testRelay() {
  Config cfg;
  assert(!relay.operate(cfg,"inverter.on"));
  cfg.relayMode=1;
  assert(relay.operate(cfg,"inverter.on") && high);
  assert(!relay.operate(cfg,"inverter.pulse"));
  assert(relay.operate(cfg,"inverter.off") && !high);
  cfg.relayMode=2;
  assert(!relay.operate(cfg,"inverter.on"));
  for (int duration:{100,500,5000}) {
    clockMs+=6000;
    cfg.pulseMs=duration;
    assert(relay.operate(cfg,"inverter.pulse") && high && ms==unsigned(duration));
    assert(!relay.operate(cfg,"inverter.pulse"));
    relay.release();
    assert(!high && !relay.operate(cfg,"inverter.pulse"));
  }
  clockMs+=7000;
  timerOK=false;
  assert(!relay.operate(cfg,"inverter.pulse") && !high && !relay.active);
  timerOK=true;
  std::cout<<"Relay passed: modes, pulse limits, overlap, cooldown and timer failure.\n";
}
string sign(const string &key,const string &nonce,const string &op) {
  string body=nonce+"\nbench\n"+op;
  uint8_t mac[32];
  HMAC(EVP_sha256(),key.c_str(),key.size(),(const uint8_t*)body.c_str(),body.size(),mac,nullptr);
  string result;
  for (auto b:mac) { char s[3]; snprintf(s,3,"%02x",b);result+=s; }
  return "{\"nonce\":\""+nonce+"\",\"id\":\"bench\",\"op\":\""+op+"\",\"mac\":\""+result+"\"}";
}
namespace ve {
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

}
// Respond on the fake UARTs, using the same acquisition and command code as the board.
void simulate(Acquisition &bus, int &fets, bool &on) {
  Serial1=Serial2=FakePort{};
  bus.bCmd=bus.waiting=0;
  int limit=300;
  for(int i=0; i<30 && bus.writing(); ++i) {
    clockMs+=100;
    Serial1.sent.clear(); Serial2.sent.clear();
    bus.tick(true,true);
    if (!Serial1.sent.empty()) {
      const auto &s=Serial1.sent;
      if (uint8_t(s[1])==0x5a) fets=uint8_t(s[5])^3;
      else if (s[2]==5) Serial1.input(identity);
      else if (s[2]==3) Serial1.input(status(fets));
    }
    const string &q=Serial2.sent;
    if (q==":451\n") Serial2.input(ve::identity);
    if (q==":154\n") Serial2.input(ve::ping);
    if (q==":70202004A\n") Serial2.input(ve::mask);
    if (q==":70002004C\n") Serial2.input(on?ve::on:ve::off);
    if (q==":70102004B\n") Serial2.input(on?ve::bulk:ve::idle);
    if (q==":7DAED0087\n") Serial2.input(ve::healthy);
    if (q==":707020045\n") Serial2.input(ve::softOff);
    if (q==ve::packet(7,{14,32,0})) Serial2.input(ve::packet(7,{14,32,0,0}));
    if (q==ve::packet(7,{240,237,0}))
      Serial2.input(ve::packet(7,{240,237,0,limit&255,limit>>8}));
    if (q==ve::packet(8,{240,237,0,150,0})) { limit=150; Serial2.input(q); }
    if (q==ve::setOn || q==ve::setOff) {on=q==ve::setOn; Serial2.input(q);}
  }
  assert(!bus.writing());
}
void mqttTest(bool bridge) {
  Config cfg;
  Acquisition bus;
  Remote remote;
  cfg.relayMode=1;
  cfg.remote=cfg.relayWrite=true;
  string key(32,'x'); // synthetic host fixture
  strcpy(cfg.commandKey,key.c_str());
  vector<string> results;
  auto send=[&](const char *topic, JsonDocument &doc) {
    string s;
    serializeJson(doc,s);
    assert(!doc.overflowed() && s.size()<2560);
    if(bridge) std::cout<<topic<<" "<<s<<std::endl;
    if (doc.containsKey("result")) results.push_back(doc["result"].as<string>());
    return true;
  };
  unsigned session=1;
  auto run=[&](const string &msg) {
    Incoming in{};
    in.received=clockMs; in.session=session;
    assert(msg.size()<=240);
    strcpy(in.data,msg.c_str());
    remote.run(session,msg.empty()?nullptr:&in,cfg,bus,relay,send);
  };
  cfg.plant.auxRemote=bridge;
  cfg.plant.rule[0].first=1;
  cfg.plant.heater=1;
  cfg.limitCap=20;
  cfg.veWrite=cfg.bmsWrite=bridge;
  run("");
  if (bridge) {
    string line;
    int fets=3;
    bool on=true;
    while (getline(std::cin,line)) {
      clockMs+=5100;
      bus.lastBasic=clockMs;
      bus.pack.series=4;
      bus.pack.fets=fets;
      for(auto &s:bus.samples) {s.at=clockMs;s.flag=0;}
      run(line);
      if (remote.pending) {
        simulate(bus,fets,on);
        run("");
      }
    }
    return;
  }
  auto req=[&](const string &op){ return sign(key,remote.nonce,op); };
  for(auto op:{"bms.read","victron.read","inverter.read"}) {
    run(req(op)); assert(results.back()=="snapshot");
  }
  for(auto op:{"bms.charge_on","victron.enable","inverter.pulse","typo"}) {
    run(req(op)); assert(results.back()=="rejected");
  }
  run(req("heater.auto"));assert(results.back()=="rejected");
  run(req("aux1.hand"));assert(results.back()=="rejected");
  run(req("inverter.on")); assert(high && results.back()=="output");
  auto off=req("inverter.off");
  run(sign("wrong",remote.nonce,"inverter.off"));
  run("{}"); clockMs+=15000; run(off);
  assert(remote.refused==3 && high);
  off=req("inverter.off"); ++session; run(off); assert(high);
  off=req("inverter.off"); run(off); assert(!high);
  run(req("inverter.on")); run(off); assert(high);
  cfg.veWrite=true; cfg.bms=false;
  for(auto &s:bus.samples) { s.at=clockMs; s.flag=0; }
  run(req("victron.disable")); assert(bus.control.busy() && remote.pending);
  bus.tick(false,false); run(""); assert(results.back()=="rejected");
  cfg.bms=cfg.bmsWrite=true;
  bus.lastBasic=clockMs; bus.pack.series=4;
  run(req("bms.charge_off")); assert(bus.fet.busy() && remote.pending);
  bus.tick(true,false); run(""); assert(results.back()=="rejected");
  clockMs+=6000;
  bus.lastBasic=clockMs; bus.pack.series=4; bus.pack.fets=3;
  for(auto &s:bus.samples) { s.at=clockMs; s.flag=0; }
  for(auto op:{"victron.limit.0","victron.limit.21","victron.limit.02","victron.limit.1.5",
               "victron.limit.-1","victron.limit.","victron.limit.1x","bms.both_off"}) {
    run(req(op)); assert(results.back()=="rejected");
  }
  int fets=3; bool on=true;
  for(auto op:{"victron.limit.15","bms.charge_only","bms.supply_only","bms.both_on"}) {
    clockMs+=5100;
    bus.lastBasic=clockMs;
    for(auto &s:bus.samples) { s.at=clockMs; s.flag=0; }
    run(req(op)); assert(results.back()=="accepted");
    simulate(bus,fets,on); run(""); assert(results.back()=="verified");
    if(op[0]=='v') {
      DynamicJsonDocument doc(4608); bus.live(doc.to<JsonObject>());
      assert(doc["limit_a"]==15);
      assert(!bus.control.startLimit(20,20,clockMs+6000));
    } else assert(fets==(op[4]=='c'?1:op[4]=='s'?2:3));
  }
  std::cout<<"Signed MQTT passed: snapshots, permissions, stale session, wrong key, expiry, duplicate and cancellation.\n";
}
int main(int argc,char **) {
  setupRelayTest();
  if (argc==1) {batteryTest();testRelay();}
  mqttTest(argc>1);
}
