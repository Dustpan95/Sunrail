#include "Acquisition.h"
#include <cassert>
#include <iostream>
#include <map>
#include <vector>
using namespace std;
using sunrail::VePolling;
static string packet(int cmd, vector<uint8_t> data) {
  char pair[4];
  string s=":"+to_string(cmd);
  uint8_t sum=0x55-cmd;
  for (auto c:data) sum-=c;
  data.push_back(sum);
  for (auto c:data) { snprintf(pair,sizeof(pair),"%02X",unsigned(c)); s+=pair; }
  return s+"\n";
}
static int indexOf(uint16_t id){
  for(int j=0;j<NR;++j) if(regs[j].id==id) return j;
  assert(false); return -1;
}
struct LinkTest {
  Acquisition bus;
  uint16_t pid=0xA056,fw=0x4174;
  map<uint16_t,unsigned> reads;
  int reject=0, flag=1;
  bool tempAvailable=false;
  LinkTest(){
    Serial1=Serial2=FakePort{};
#ifdef SUNRAIL_C6
    bus.receiveOnly=false;
#endif
  }
  void step(){
    clockMs+=70;
    auto &p=victronPort(); p.sent.clear(); bus.tick(false);
    const auto id=bus.waiting;
    if(!id) { assert(p.sent.empty()); return; }
    ++reads[id];
    if(id==1 || id==4) {
      const auto word=id==1?fw:pid;
      assert(p.sent==(id==1?":154\n":":451\n"));
      p.input(packet(id==1?5:1,{uint8_t(word),uint8_t(word>>8)}));return;
    }
    char getFrame[12]; wire::get(getFrame,id);assert(p.sent==getFrame);
    vector<uint8_t> data={uint8_t(id),uint8_t(id>>8),uint8_t(id==reject?flag:0)};
    if (id!=reject) {
      if(id>=0x104f && id<=0x106e) data.resize(3+34,0);
      else {
        int width=regs[indexOf(id)].width;
        uint32_t value=id==0x0140 ? 0x6074 : id==0xEDEC ? (tempAvailable?29815:65535) : 1;
        for(int k=0;k<width;k++) data.push_back(uint8_t(value>>(8*k)));
      }
    }
    p.input(packet(7,data));
  }
  void run(int n) { while(n-->0) step(); }
};
int main(){
  for(unsigned fw:{0x0128,0x0129,0x0141,0x0142,0x0143,0x0144,0x0174}){
    VePolling p{0xA056,uint16_t(fw|0x4000),false,0};
    assert(p.allows(0x0205)==(fw>=0x129 && fw<=0x143));
    assert(p.allows(0x0207)==(fw>=0x144));
    assert(p.allows(0xEDFC)==(fw<0x142));
    assert(p.allows(0xEDCA)==(fw>=0x142 && fw!=0x174));
    assert(p.allows(0xEDEC)==(fw>=0x130));
    assert(p.allows(0xEDB3)==(fw>=0x142));
  }
  VePolling unknown{0,0,false,0},blue{0xA044,0x4174,false,0},small{0xA053,0x4174,false,0},
    old{0x0300,0x4112,false,0},other{0xA058,0x4174,false,0},next{0xA056,0x4175,false,0},
    rs{0xA110,0x4174,false,0},limited{0xA056,0x4174,true,0};
  for(auto id:{0x0205,0x0207,0xEDCA,0xEDFC})assert(!unknown.allows(id));
  assert(!blue.allows(0x0207) && !small.allows(0xEDBD));
  assert(!old.allows(0x104f) && !old.allows(0xEDD0) && !old.allows(0x0140));
  assert(other.allows(0xEDCA) && next.allows(0xEDCA));
  assert(rs.allows(0x0207) && rs.physical(0xEDD5)==0xED8D && rs.physical(0xEDD7)==0xED8F);
  for(auto id:{0xEDBD,0xEDFE,0xEDE8,0xEDFD,0x1050,0x106e})assert(!limited.allows(id));
  LinkTest a;
  a.run(684000/70);
  auto &b=a.bus;
  assert(b.veOK() && !b.rejected && !b.ve.bad && !b.ve.timeouts);
  for(auto r:regs){
    bool skip=r.id==0x0205 || r.id==0xEDCA || r.id==0xEDFC;
    assert(skip==(a.reads[r.id]==0));
    if(skip)assert(b.registerFlag(indexOf(r.id))==-4);
  }
  const int temp=indexOf(0xEDEC);
  assert(b.samples[temp].flag==-2 && a.reads[0xEDEC]>1);
  assert(b.samples[indexOf(0x0207)].value==1 && a.reads[0x0207]>500);
  cout<<"A056 app 1.74, 684 simulated seconds: "<<b.ve.frames<<" GET replies, "<<a.reads[0x0207]
      <<" current off-reason reads, zero 0205/EDCA/EDFC requests or errors."<<endl;
  a.tempAvailable=true;a.reject=0xEDFB;
  a.run(1200);
  int j=indexOf(a.reject);
  assert(b.samples[temp].value==25 && !b.samples[temp].flag);
  assert(b.rejected==1 && b.lastReject==a.reject && b.lastRejectFlag==1 &&
         b.rejectCount[j]==1 && b.registerFlag(j)==1);
  b.refresh();a.run(850);assert(b.rejected==1);
  b.refresh(true);a.run(850);assert(b.rejected==2);
  a.flag=4; b.refresh(true); a.run(850);
  assert(b.rejected>3 && b.lastRejectFlag==4 && b.registerFlag(j)==4);
  a.reject=0; a.run(850);assert(!b.registerFlag(j));
  clockMs+=9000; victronPort().rx.clear(); b.tick(false);
  assert(!b.product && !b.firmware && !b.haveCaps && !b.unsupported);
  // The outage tick can launch another GET on the disconnected port.
  // Let that real timeout expire before attaching the replacement charger.
  const uint32_t timeouts=b.ve.timeouts;
  const bool outstanding=b.waiting!=0;
  clockMs+=301;
  a.pid=0xA058;a.fw=0x4141;a.reads.clear();a.run(1200);
  assert(b.ve.timeouts==timeouts+unsigned(outstanding));
  assert(a.reads[0x0205] && a.reads[0xEDFC] && !a.reads[0x0207] && !a.reads[0xEDCA]);
  cout<<"Legacy handover, capability gates, no-value recovery, rejection visibility and rescan passed.\n";
}
