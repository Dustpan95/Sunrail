#include <Arduino.h>
#include "Reader.h"
#include <cassert>
#include <iostream>
int main(){
  FakePort &s=Serial1,&b=Serial2;
  BenchReader r;
  uint32_t now=0xffffff00;
  for(unsigned i=0;i<200;++i){
    r.tick(s,b,now);
    char req[12];
    const auto &reg=regs[BenchReader::regIndex(i%5)];
    wire::get(req,reg.id);
    assert(s.sent==req && s.sent[1]=='7');
    if(!b.sent.empty()){
      assert(b.sent==std::string("\xdd\xa5\x03\x00\xff\xfd\x77",7));
      uint8_t j[34]={0xdd,3,0,27,5,20};
      j[21]=32;j[23]=74;j[24]=2;j[25]=4;j[26]=2;
      j[27]=10;j[28]=161;j[29]=11;j[30]=7;
      uint16_t check=0;
      for(int k=2;k<=30;k++)check-=j[k];
      j[31]=check>>8;j[32]=check;j[33]=0x77;
      b.input(std::string((char*)j,sizeof j));
      b.sent.clear();
    }
    // Synthesize a matching 07 response including unavailable battery sense.
    uint8_t payload[]={uint8_t(reg.id),uint8_t(reg.id>>8),0,0,0,0,0};
    if(i%5==3)payload[3]=payload[4]=255;
    if(i%5==2){payload[3]=0x2e;payload[4]=0xfb;}
    std::string v=":7";
    uint8_t sum=0x55-7;
    char pair[3];
    for(int k=0;k<3+reg.width;++k){
      sum-=payload[k];snprintf(pair,3,"%02X",payload[k]);v+=pair;
    }
    snprintf(pair,3,"%02X",unsigned(sum));v+=pair;
    s.input(v+"\n");r.tick(s,b,now+2);
    assert(r.battery(now+2) && r.pack.temps[0]==-1 && r.pack.protect==32);
    assert(r.live(i%5,now+2)==(i%5!=3));
    if(i%5==2)assert(r.value[2]==-12.34);
    now+=300;
  }
  b.input(std::string("\xdd\x03\x00\x00\x01\x02\x77",7));
  r.tick(s,b,now+6100);
  assert(!r.battery(now+6100) && !r.live(0,now+6100));
  r.tick(s,b,now);
  assert(!r.battery(now) && !r.live(0,now));
  std::cout<<"Two bus readers: GET only, signed and missing temperatures, errors, expiry, rollover passed.\n";
}
