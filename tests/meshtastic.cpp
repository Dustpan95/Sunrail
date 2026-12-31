#include "Acquisition.h"
#include "Config.h"
#include "heltec/MeshFrame.h"
#include <openssl/evp.h>
#include <cassert>
#include <iostream>
static bool encrypt(const uint8_t *k,uint8_t *iv,const uint8_t *in,size_t n,uint8_t *out){
  int bytes=0;
  auto ctx=EVP_CIPHER_CTX_new();
  bool ok=ctx && EVP_EncryptInit_ex(ctx,EVP_aes_256_ctr(),nullptr,k,iv)==1 &&
          EVP_EncryptUpdate(ctx,out,&bytes,in,n)==1 && bytes==int(n);
  EVP_CIPHER_CTX_free(ctx);return ok;
}
int main(){
  Config cfg;
  assert(cfg.load()&&!cfg.meshEnabled);
  DynamicJsonDocument input(8192);
  cfg.write(input.to<JsonObject>());
  assert(!input.containsKey("meshKey")&&!input["meshKeySet"]);
  input["meshEnabled"]=true;
  auto valid=[&](){Config c=cfg;return c.read(input.as<JsonObject>());};
  const char* key="000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";
  input["meshKey"]=key;input["meshSlot"]=20;assert(!valid());
  input["meshConfirm"]=true;assert(valid());
  for(int slot=0;slot<=105;slot++){input["meshSlot"]=slot;assert(valid()==(slot>0&&slot<=104));}
  input["meshSlot"]=20;
  input["meshKey"]="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
  assert(!valid());
  input["meshKey"]=key;
  input["plant"]["a"]["label"]="Shed lights";
  assert(cfg.read(input.as<JsonObject>())&&cfg.store());
  Config reboot;
  assert(reboot.load(true)&&reboot.meshEnabled&&!strcmp(reboot.plant.rule[0].label,"Shed lights"));
  reboot.write(input.to<JsonObject>());
  assert(input["meshKeySet"]==true&&!input.containsKey("meshKey"));
  assert(reboot.read(input.as<JsonObject>()));
  air::Channel ch;
  assert(reboot.meshChannel(ch)&&ch.slot==20);
  air::Frame frame;
  air::Report r;
  assert(!frame.encode(ch,10,1,r,encrypt));
  strcpy(r.text,"SR 80% 13.21V +1.2A BMS 0000 PV 25.0V 100W");
  assert(frame.encode(ch,0x13243546,0x88aaccdd,r,encrypt));
  // Independently encoded Data fields, US Sunrail channel, static synthetic key.
  const char *expected="ffffffff46352413ddccaa88425e00467359fb49e21f96fce42e7ad2af4458f19a62fe711143f62822d0de1431adc21a245409b46c170490a3d4b0636112";
  assert(strlen(expected)==frame.size*2);
  for(size_t i=0;i<frame.size;i++)
    assert(frame.bytes[i]==(air::Channel::digit(expected[2*i])*16+air::Channel::digit(expected[2*i+1])));
  air::Pace pace;r.at=1000;assert(pace.due(r,1000));assert(!pace.due(r,900001));
  r.at=119999;r.flags=1;assert(!pace.due(r,r.at));
  r.at=121000;assert(pace.due(r,r.at));
  r.at+=899999;assert(!pace.due(r,r.at));++r.at;assert(pace.due(r,r.at));
  input["meshSlot"]=12;assert(!reboot.read(input.as<JsonObject>()));
  input["meshEnabled"]=false;input["forgetMeshKey"]=true;
  assert(reboot.read(input.as<JsonObject>()) && !*reboot.meshKey && !reboot.meshEnabled);
  std::cout<<"Heltec RF opt-in, slot boundaries, key redaction, encrypted text vector, pacing, NVS and forget passed\n";
}
