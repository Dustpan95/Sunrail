#include "Acquisition.h"
#include <cassert>
#include "ZigbeeMeter.h"
#include <iostream>

int main(){
  using namespace zbmeter;
  Acquisition bus;
  assert(!remembered() && !Zigbee.up && state==Idle);
  assert(join() && !join());
  int step=0;
  onDelay=[&](){
    if(!step){
      assert(Zigbee.erase);
      if(clockMs<121000)return;
      assert(!Zigbee.up && state==Expired);
      assert(join());++step;return;
    }
    if(step==1){
      if(!Zigbee.up)return;
      assert(state==Joining);
      Zigbee.link=true;
      double measurements[]={37.42,150,4.1,13.5,10.8};
      for(int i=0;i<5;i++)bus.samples[i]={measurements[i],clockMs,0};
      tick(bus);++step;return;
    }
    if(step==2){
      assert(state==Joined && channel==20 && saved);
      auto &p=*Zigbee.meters[1],&b=*Zigbee.meters[2];
      assert(p.values[V]==3742&&p.divisor[V]==100&&p.values[A]==41&&p.values[W]==150);
      assert(b.values[V]==1350&&b.values[A]==108&&b.values[W]==146);
      clockMs+=9000;tick(bus);++step;return;
    }
    if(step==3){
      assert(Zigbee.meters[1]->values[W]==INT16_MIN);
      Zigbee.link=false;++step;return;
    }
    assert(state==Rejoining && !join());
    assert(remembered(true,false) && !remembered());
    throw 123;
  };
  try{task();assert(false);}catch(int result){assert(result==123);}
  std::cout<<"Zigbee timeout, retry, commissioning, scales, expiry, lost parent and forget passed\n";
}
