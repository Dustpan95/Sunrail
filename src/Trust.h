#pragma once
#include <WiFiClientSecure.h>
#include <mbedtls/x509_crt.h>
struct Trust {
  char pem[3001]={};
  void load() {
    nvs_handle_t h;
    if(nvs_open("sunrail",NVS_READONLY,&h)!=ESP_OK)return;
    size_t n=sizeof pem;
    if(nvs_get_str(h,"brokerCA",pem,&n)!=ESP_OK)pem[0]=0;
    nvs_close(h);
  }
  bool store(const String &s) {
    if(!s.startsWith("-----BEGIN CERTIFICATE-----") || s.length()>3000 ||
       strlen(s.c_str())!=s.length())return false;
    mbedtls_x509_crt cert;
    mbedtls_x509_crt_init(&cert);
    bool valid=mbedtls_x509_crt_parse(&cert,(const unsigned char*)s.c_str(),s.length()+1)==0 &&
#if defined(SUNRAIL_C6) || ESP_IDF_VERSION_MAJOR >= 6
               mbedtls_x509_crt_get_ca_istrue(&cert) == 1 && !cert.next;
#else
               cert.ca_istrue && !cert.next;
#endif
    mbedtls_x509_crt_free(&cert);
    nvs_handle_t h;
    if(!valid || nvs_open("sunrail",NVS_READWRITE,&h)!=ESP_OK)return false;
    bool ok=nvs_set_str(h,"brokerCA",s.c_str())==ESP_OK && nvs_commit(h)==ESP_OK;
    nvs_close(h);return ok;
  }
};
