#pragma once
#include "Outputs.h"
#if defined(ESP_IDF_VERSION_MAJOR) && ESP_IDF_VERSION_MAJOR >= 6
#include <psa/crypto.h>
#else
#include <mbedtls/md.h>
#endif

struct Incoming {
  unsigned session;
  uint64_t received;
  char data[241];
};

struct Remote {
  unsigned session = 0;
  uint64_t issued = 0, advertised = 0;
  char nonce[33] = {}, id[25] = {}, op[25] = {};
  bool pending = false;
  uint32_t refused = 0;

  void reset() {
    session = 0;
    pending = false;
    nonce[0] = 0;
  }
  bool current(unsigned s) const {
    return s && s==session && nonce[0] && uptimeMs()-issued < 15000;
  }
  void rotate(unsigned s) {
    session = s;
    issued = uptimeMs();
    advertised = 0;
    for (int i=0; i<4; ++i)
      snprintf(nonce+8*i,9,"%08lx",(unsigned long)esp_random());
  }
  static bool textField(JsonVariantConst v, size_t limit) {
    if (!v.is<const char *>()) return false;
    auto str = v.as<JsonString>();
    return str.size() && str.size()<=limit && str.size()==strlen(str.c_str()) &&
           strspn(str.c_str(),"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")==str.size();
  }
  bool authenticate(const Incoming &in, const Config &cfg) {
    if (!cfg.remote || !current(in.session) || uptimeMs()-in.received >= 2000 ||
        pending || strlen(cfg.commandKey)<32) return false;
    StaticJsonDocument<512> d;
    if (deserializeJson(d,in.data) || !d.is<JsonObject>() || d.size()!=4 ||
        !textField(d["id"],24) || !textField(d["op"],24) ||
        !textField(d["nonce"],32) || d["nonce"]!=nonce ||
        !textField(d["mac"],64) || strlen(d["mac"].as<const char *>())!=64)
      return false;
    char body[96];
    int n = snprintf(body,sizeof body,"%s\n%s\n%s",nonce,d["id"].as<const char *>(),
                     d["op"].as<const char *>());
    uint8_t sum[32];
#if defined(ESP_IDF_VERSION_MAJOR) && ESP_IDF_VERSION_MAJOR >= 6
    if(n<0 || size_t(n)>=sizeof body)return false;
    psa_key_attributes_t attr=PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attr,PSA_KEY_TYPE_HMAC);
    psa_set_key_algorithm(&attr,PSA_ALG_HMAC(PSA_ALG_SHA_256));
    psa_set_key_usage_flags(&attr,PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_key_id_t key=0;
    if(psa_import_key(&attr,(const uint8_t*)cfg.commandKey,strlen(cfg.commandKey),&key)!=PSA_SUCCESS)return false;
    size_t length=0;
    auto result=psa_mac_compute(key,PSA_ALG_HMAC(PSA_ALG_SHA_256),(const uint8_t*)body,n,sum,sizeof sum,&length);
    psa_destroy_key(key);
    if(result!=PSA_SUCCESS||length!=sizeof sum)return false;
#else
    const auto *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!md || n<0 || size_t(n)>=sizeof body ||
        mbedtls_md_hmac(md,(const uint8_t*)cfg.commandKey,strlen(cfg.commandKey),
                        (const uint8_t*)body,n,sum)) return false;
#endif
    const char *hex = "0123456789abcdef", *mac = d["mac"];
    unsigned diff = 0;
    for (int i=0; i<32; ++i) {
      diff |= mac[2*i] ^ hex[sum[i]>>4];
      diff |= mac[2*i+1] ^ hex[sum[i]&15];
    }
    if (diff) return false;
    strcpy(id,d["id"].as<const char *>());
    strcpy(op,d["op"].as<const char *>());
    nonce[0] = 0; // consume before dispatch, even for no-op or rejection
    return true;
  }
  template<class Send>
  void answer(const char *result, const char *detail, const Config &cfg,
              Acquisition &bus, Relay &relay, Send send) {
    DynamicJsonDocument doc(4608);
    doc["id"] = id;
    doc["op"] = op;
    doc["result"] = result;
    doc["detail"] = detail;
    if (!strncmp(op,"victron.",8)) bus.live(doc.createNestedObject("data"));
    if (!strncmp(op,"bms.",4)) bus.battery(doc.createNestedObject("data"));
    if (!strncmp(op,"inverter.",9)) relay.report(cfg,doc.createNestedObject("data"));
    if (!strncmp(op,"plant.",6) || !strncmp(op,"aux",3) || !strncmp(op,"heater.",7))
      relay.reportPlant(doc.createNestedObject("data"),cfg,bus);
    send("response",doc);
  }
  template<class Send>
  void run(unsigned s, const Incoming *in, const Config &cfg,
           Acquisition &bus, Relay &relay, Send send) {
    if (!cfg.remote || !s) { reset(); return; }
    if (session != s) { reset(); rotate(s); }
    if (pending && !bus.writing()) {
      const bool bms = op[0]=='b';
      const bool ok = bms ? bus.fet.verified : bus.control.verified;
      const bool wrote = bms ? bus.fet.written : bus.control.written;
      answer(ok ? "verified" : (wrote ? "unverified" : "rejected"),
             bms ? bus.fet.status : bus.control.status,cfg,bus,relay,send);
      pending = false;
    }
    if (in) {
      if (!authenticate(*in,cfg)) ++refused;
      else {
        Outcome result=dispatch(op,cfg,bus,relay,true);
        if(result==Outcome::Accepted || result==Outcome::Output)relay.recordCommand(op,true);
        if(result==Outcome::Rejected)relay.log("mqtt rejected");
        switch (result) {
        case Outcome::Read:
          answer("snapshot","Check quality and data age.",cfg,bus,relay,send);
          break;
        case Outcome::Accepted:
          pending = true;
          answer("accepted","Checking device. Wait for readback.",cfg,bus,relay,send);
          break;
        case Outcome::PlantCommand:
          answer("output","Request recorded. Check interlocks and live output.",cfg,bus,relay,send);
          break;
        case Outcome::Output:
          answer("output","Relay commanded. Inverter state unknown.",cfg,bus,relay,send);
          break;
        default:
          answer("rejected","Check permission, mode, freshness, protection and cooldown.",cfg,bus,relay,send);
        }
      }
    }
    if (pending) return;
    if (!current(s)) rotate(s);
    if (!advertised || uptimeMs()-advertised >= 3000) {
      StaticJsonDocument<384> state;
      state["nonce"] = nonce;
      state["valid_ms"] = 15000 - (uptimeMs()-issued);
      state["limit_cap_a"] = cfg.limitCap;
      state["ve_write"] = cfg.veWrite;
      state["bms_write"] = cfg.bmsWrite;
      state["relay_write"] = cfg.relayWrite;
      if (send("control",state)) advertised = uptimeMs();
    }
  }
};
