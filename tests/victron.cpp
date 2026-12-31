#include "CommandGate.h"
#include <cassert>
#include <iostream>
#include <string>
using std::string;
static auto &unusedPort(){
#ifdef SUNRAIL_C6
  return Serial2;
#else
  return Serial1;
#endif
}
static string frame(int cmd,std::initializer_list<int> bytes) {
  char s[5];
  int sum=0x55-cmd;
  string result=":"+std::to_string(cmd);
  for(auto b:bytes){snprintf(s,sizeof s,"%02X",b&255);result+=s;sum-=b;}
  snprintf(s,sizeof s,"%02X",sum&255);
  return result+s+"\n";
}
static void solo(uint16_t pid,bool padded,bool enable,bool eligible) {
  clockMs=(1ULL<<32)-650;
  Serial1=Serial2=FakePort{};
  Acquisition bus;
#ifdef SUNRAIL_C6
  bus.receiveOnly=false;
#endif

  for(int i:{0,1,3,4}){bus.samples[i].flag=0;bus.samples[i].at=clockMs;}
  CommandGate gate;
  assert(gate.issue(bus.control,true,42)==42);
  const char *req=enable?R"({"enable":true,"challenge":42})":R"({"enable":false,"challenge":42})";
  assert(gate.submit(bus,true,false,req,strlen(req))==202);
  int writes=0;
  auto step=[&](string reply) {
    clockMs+=80;
    victronPort().input(reply);victronPort().sent.clear();bus.tick(false,true);
    assert(unusedPort().sent.empty());
    if(victronPort().sent.find(":8")==0)writes++;
    return victronPort().sent;
  };
  const auto id=padded?frame(1,{0,pid&255,pid>>8,255}):frame(1,{pid&255,pid>>8});
  const auto target=enable?1:4;
  assert(step("")==":451\n");
  auto challenge=step(id);
  if(!eligible) { assert(challenge==frame(7,{0xbb,0xed,0})&&!bus.control.busy()&&!writes); return; }
  assert(challenge==":154\n");
  assert(step(frame(5,{0x44,0x41}))==frame(7,{2,2,0}));
  assert(step(frame(7,{2,2,0,2,0,0,0}))==frame(7,{0,2,0}));
  assert(step(frame(7,{0,2,0,enable?4:1}))==frame(7,{1,2,0}));
  auto tx=step(frame(7,{1,2,0,enable?0:3}));
  if(enable){
    assert(tx==frame(7,{0xda,0xed,0}));
    assert(step(frame(7,{0xda,0xed,0,0}))==frame(7,{7,2,0}));
    tx=step(frame(7,{7,2,0,4,0,0,0}));
  }
  assert(tx==frame(8,{0,2,0,target})&&writes==1&&!bus.control.verified);
  assert(step(tx)==frame(7,{0,2,0})&&!bus.control.verified);
  step(frame(7,{0,2,0,target}));
  assert(bus.control.verified&&writes==1&&!bus.control.busy());
}
int main(){
  wire::Hex parser;
  for(char c:string(":1000351\n"))assert(parser.feed(c)==(c=='\n'));
  assert(wire::productId(parser.bytes,parser.n)==0x300);
  const uint8_t malformed[]={1,0,0x56,0xa0,1,0};
  assert(!wire::productId(malformed,6) && !wire::productId(malformed,5));
  for (bool padded:{true,false}) for(bool enable:{true,false}){
    for(int pid:{0xa056,0xa07e,0xa058})solo(pid,padded,enable,true);
    for(int pid:{0xa057,0xa041,0xa078,0,0xffff})solo(pid,padded,enable,false);
  }
  // A controller plugged in late must not wait for the quarter-hour rescan.
  Serial1=Serial2=FakePort{};Acquisition bus;
#ifdef SUNRAIL_C6
  bus.receiveOnly=false;
#endif
  clockMs=100;
  // Two hours offline, then restore on the same UART. Include millis wrap.
  clockMs=(1ULL<<32)-15000;
  constexpr int reconnect=250+7200000/70;
  for(int n=0;n<reconnect+190;n++){
    clockMs+=70;
    if (((n>=160&&n<250)||n>=reconnect)&&bus.waiting) {
      if(bus.waiting==1)victronPort().input(frame(5,{0x70,0x41}));
      else if(bus.waiting==4)victronPort().input(frame(1,{0x56,0xa0}));
      else for (auto r:regs)if(bus.waiting==r.id) {
        int l=r.id&255,h=r.id>>8;
        victronPort().input(r.width==4?frame(7,{l,h,0,1,0,0,0}):
                      r.width==2?frame(7,{l,h,0,1,0}):frame(7,{l,h,0,1}));
      }
    }
    victronPort().sent.clear();bus.tick(false,false);
    assert(unusedPort().sent.empty()&&victronPort().sent.find(":8")!=0);
    if(n==reconnect-1)assert(!bus.veOK()&&!bus.product&&!bus.firmware);
    if(n==249)assert(bus.veOK()&&bus.product==0xa056&&bus.firmware==0x4170);
  }
  assert(bus.veOK()&&bus.product==0xa056&&bus.firmware==0x4170);
  std::cout<<"Victron-only: 12 switch cycles, 20 unsupported-ID blocks, short/padded identity, delayed hookup, 2h outage and recovery over wrap, silent JBD and zero automatic writes passed.\n";
}
