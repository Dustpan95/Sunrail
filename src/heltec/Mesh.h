#pragma once
#include "MeshFrame.h"
#include <RadioLib.h>
#include <SPI.h>
#if ESP_IDF_VERSION_MAJOR >= 6
#include <psa/crypto.h>
#else
#include <mbedtls/aes.h>
#endif

namespace air {
static QueueHandle_t reports=nullptr;
static Channel channel;
static std::atomic<const char*> state{"Off"};
static std::atomic<uint32_t> accepted{0},refused{0},skipped{0},lastSent{0};
static std::atomic<bool> paused{true};
static uint32_t sender=0;
inline const char *status(){return state.load();}
inline bool encrypt(const uint8_t *key,uint8_t *iv,const uint8_t *in,size_t len,uint8_t *out){
#if ESP_IDF_VERSION_MAJOR >= 6
  if(psa_crypto_init()!=PSA_SUCCESS)return false;
  psa_key_attributes_t attr=PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&attr,PSA_KEY_TYPE_AES);
  psa_set_key_usage_flags(&attr,PSA_KEY_USAGE_ENCRYPT);
  psa_set_key_algorithm(&attr,PSA_ALG_CTR);
  psa_key_id_t id=0;
  if(psa_import_key(&attr,key,32,&id)!=PSA_SUCCESS)return false;
  psa_cipher_operation_t op=PSA_CIPHER_OPERATION_INIT;
  size_t used=0,tail=0;
  bool ok=psa_cipher_encrypt_setup(&op,id,PSA_ALG_CTR)==PSA_SUCCESS &&
    psa_cipher_set_iv(&op,iv,16)==PSA_SUCCESS &&
    psa_cipher_update(&op,in,len,out,160,&used)==PSA_SUCCESS &&
    psa_cipher_finish(&op,out+used,160-used,&tail)==PSA_SUCCESS && used+tail==len;
  psa_cipher_abort(&op);psa_destroy_key(id);
  return ok;
#else
  mbedtls_aes_context ctx;
  mbedtls_aes_init(&ctx);
  size_t offset=0;uint8_t block[16]={};
  bool ok=!mbedtls_aes_setkey_enc(&ctx,key,256) &&
    !mbedtls_aes_crypt_ctr(&ctx,len,&offset,iv,block,in,out);
  mbedtls_aes_free(&ctx);
  return ok;
#endif
}
// Reserve packet IDs before use so a reboot cannot replay the previous counter.
inline bool nextId(uint32_t &value){
  static uint32_t end=0;
  if(value==end){
    nvs_handle_t h;
    if(nvs_open("sunrail-mesh",NVS_READWRITE,&h)!=ESP_OK)return false;
    uint32_t first=0;
    auto rc=nvs_get_u32(h,"next",&first);
    if(rc==ESP_ERR_NVS_NOT_FOUND)first=(esp_random()&0x3fffffff)+1;
    bool ok=(rc==ESP_OK||rc==ESP_ERR_NVS_NOT_FOUND) && first && first<=UINT32_MAX-256 &&
      nvs_set_u32(h,"next",first+256)==ESP_OK && nvs_commit(h)==ESP_OK;
    nvs_close(h);
    if(!ok)return false;
    value=first;end=first+255;
  }else ++value;
  return true;
}
inline void worker(void*){
  // V3 high band SX1262. NSS, DIO1, RESET, BUSY. The radio owns this SPI bus.
  SPI.begin(9,11,10,8);
  static Module module(8,14,12,13);
  static SX1262 radio(&module);
  if(radio.begin(902.125f+0.25f*(channel.slot-1),250.0f,11,5,0x2b,10,16,1.8f)!=RADIOLIB_ERR_NONE ||
     radio.setDio2AsRfSwitch(true)!=RADIOLIB_ERR_NONE || radio.setCRC(2)!=RADIOLIB_ERR_NONE){
    state="Radio initialization failed";vTaskDelete(nullptr);return;
  }
  state="Ready";
  Pace pace;
  uint32_t packet=0;
  for(;;){
    Report report;
    if(!xQueueReceive(reports,&report,portMAX_DELAY)||paused||!pace.due(report,uptimeMs()))continue;
    if(radio.scanChannel()!=RADIOLIB_CHANNEL_FREE){++skipped;state="Channel busy or scan error";continue;}
    Frame frame;
    if(!nextId(packet)||!frame.encode(channel,sender,packet,report,encrypt)){
      ++refused;state="Storage or encryption failure";continue;
    }
    if(paused||uptimeMs()-report.at>2000){++skipped;continue;}
    if(radio.transmit(frame.bytes,frame.size)==RADIOLIB_ERR_NONE){
      ++accepted;lastSent=millis();state="Transmitted";
    }else {++refused;state="Transmit failed";}
  }
}
inline void start(const Config &cfg){
  if(!cfg.meshEnabled)return;
  uint8_t mac[6];
  WiFi.macAddress(mac);
  for(unsigned i=2;i<6;i++)sender=sender*256+mac[i];
  if(!cfg.meshChannel(channel)||sender<4||sender==UINT32_MAX){state="Configuration unavailable";return;}
  state="Starting";
  reports=xQueueCreate(1,sizeof(Report));
  if(!reports || xTaskCreate(worker,"sunrail-mesh",7168,nullptr,1,nullptr)!=pdPASS)state="Task unavailable";
}
inline void publish(const Acquisition &bus,bool inhibit){
  paused=inhibit;
  static uint64_t at=0;
  uint64_t now=uptimeMs();
  if(!reports||inhibit||now-at<1000||now<15000)return;
  at=now;
  Report r;
  r.fill(bus,now);
  xQueueOverwrite(reports,&r);
}
}
