#include <cassert>
#include "LanGrant.h"
bool cases(){
  sunrail::LanGrant g;
  constexpr char hash[]="0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
  constexpr char id[]="000102030405060708090a0b0c0d0e0f";
  uint8_t nonce[16]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
  if(!g.neighbor(0x0a010001,0x0a0100fe,0xffffff00) ||
     g.neighbor(0x0a010001,0x0a010101,0xffffff00) ||
     g.neighbor(0x0a010001,0x0a01000a,0)) return false;
  if(g.issue(42,100000,"short",nonce,0) ||
     !g.issue(42,100000,hash,nonce,10) || g.digest[31]!=0xef || g.digest[0]!=1 ||
     g.take(43,100000,id,11) || g.take(42,100001,id,11) ||
     g.take(42,100000,"000102030405060708090a0b0c0d0e00",11) ||
     !g.take(42,100000,id,30009) || g.take(42,100000,id,30009)) return false;
  return g.issue(42,100000,hash,nonce,10) && !g.take(42,100000,id,30010);
}
int main(){ assert(cases()); }
