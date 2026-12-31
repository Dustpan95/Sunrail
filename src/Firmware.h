#pragma once
#include "UpdatePolicy.h"
#include <esp_ota_ops.h>
#if defined(ESP_IDF_VERSION_MAJOR) && ESP_IDF_VERSION_MAJOR >= 6
#include <psa/crypto.h>
namespace sunrail {
using Hash=psa_hash_operation_t;
inline void shaFree(Hash *h){psa_hash_abort(h);}
inline void shaInit(Hash *h){*h=psa_hash_operation_init();}
inline int shaStart(Hash *h,int){return psa_hash_setup(h,PSA_ALG_SHA_256);}
inline int shaUpdate(Hash *h,const uint8_t *p,size_t n){return psa_hash_update(h,p,n);}
inline int shaFinish(Hash *h,uint8_t *p){
  size_t n=0;return psa_hash_finish(h,p,32,&n)==PSA_SUCCESS && n==32 ? 0 : -1;
}
}
#else
#include <mbedtls/sha256.h>
#ifdef ARDUINO_ARCH_ESP32
#include <mbedtls/version.h>
#endif

namespace sunrail {
using Hash=mbedtls_sha256_context;
constexpr auto shaFree=mbedtls_sha256_free;
constexpr auto shaInit=mbedtls_sha256_init;
#if defined(MBEDTLS_VERSION_MAJOR) && MBEDTLS_VERSION_MAJOR >= 3
constexpr auto shaStart = mbedtls_sha256_starts;
constexpr auto shaUpdate = mbedtls_sha256_update;
constexpr auto shaFinish = mbedtls_sha256_finish;
#else
constexpr auto shaStart = mbedtls_sha256_starts_ret;
constexpr auto shaUpdate = mbedtls_sha256_update_ret;
constexpr auto shaFinish = mbedtls_sha256_finish_ret;
#endif
}

#endif

// Override Arduino's immediate confirmation. On rollback-capable bootloaders,
// let the new app reach a working network and service loop first.
extern "C" bool verifyRollbackLater() { return true; }
struct Firmware {
  const esp_partition_t *slot = nullptr;
  esp_ota_handle_t handle = 0;
  sunrail::Hash sha{};
  sunrail::Envelope image;
  const char *error = "Choose a Sunrail .sru file.";
  bool active = false, ready = false, pending = false;
  uint32_t lastByte = 0;
  uint8_t prefix[sunrail::HeaderSize + 36] = {};
  size_t buffered = 0, declared = 0;
  bool receiving = false;
  bool expired() const { return uint32_t(millis() - lastByte) >= 30000; }
  bool checkTime() {
    if ((receiving || ready) && expired()) {
      abort("Update timed out.");
      return false;
    }
    return true;
  }
  void boot() {
    esp_ota_img_states_t state;
    pending = esp_ota_get_state_partition(esp_ota_get_running_partition(),
                                          &state) == ESP_OK &&
              state == ESP_OTA_IMG_PENDING_VERIFY;
  }
  void abort(const char *why) {
    if (active)
      esp_ota_abort(handle);
    sunrail::shaFree(&sha);
    receiving = ready = active = false;
    buffered = 0;
    error = why;
    slot = nullptr;
  }
  void begin(size_t length) {
    abort("No usable data received.");
    image = {};
    if (length < 65536 + sunrail::HeaderSize ||
        length > sunrail::SlotSize + sunrail::HeaderSize) {
      abort("Invalid upload length.");
      return;
    }
    declared = length;
    slot = esp_ota_get_next_update_partition(nullptr);
    const auto *running = esp_ota_get_running_partition();
    if (pending || !slot || !running ||
        !sunrail::slotPair(running->address, running->size, slot->address,
                           slot->size)) {
      abort("No inactive slot or previous boot still pending.");
      return;
    }
    receiving = true;
    error = nullptr;
    lastByte = millis();
  }
  void append(const uint8_t *p, size_t len) {
    if (len && (!image.accept(len) ||
                sunrail::shaUpdate(&sha, p, len) != 0 ||
                esp_ota_write(handle, p, len) != ESP_OK))
      abort("Write failed or excess data.");
  }
  void write(const uint8_t *p, size_t len) {
    if (!receiving || !len || !checkTime())
      return;
    lastByte = millis();
    if (!active) {
      // The transport can split either header. Do not erase flash
      // until the target, declared size and ESP application prefix all pass.
      size_t take = sizeof prefix - buffered;
      if (len < take)
        take = len;
      memcpy(prefix + buffered, p, take);
      buffered += take;
      if (buffered != sizeof prefix)
        return;
      if (!image.start(prefix, buffered, slot->size) ||
          image.size + sunrail::HeaderSize != declared) {
        abort("Wrong board, header or application size.");
        return;
      }
      if (esp_ota_begin(slot, image.size, &handle) != ESP_OK) {
        abort("Could not open inactive slot.");
        return;
      }
      active = true;
      sunrail::shaInit(&sha);
      if (sunrail::shaStart(&sha, 0) != 0) {
        abort("Digest init failed.");
        return;
      }
      append(prefix + sunrail::HeaderSize, buffered - sunrail::HeaderSize);
      if (!active)
        return;
      p += take;
      len -= take;
    }
    append(p, len);
  }
  void finish() {
    if (!receiving || !checkTime())
      return;
    if (!active) {
      abort("Incomplete firmware header.");
      return;
    }
    receiving = false;
    uint8_t actual[32];
    if (sunrail::shaFinish(&sha, actual) != 0 ||
        !image.complete(actual)) {
      abort("Truncated package or digest mismatch.");
      return;
    }
    sunrail::shaFree(&sha);
    active = false;
    if (esp_ota_end(handle) != ESP_OK) {
      abort("ESP image validation failed.");
      return;
    }
    ready = true;
  }
  bool commit() {
    if (!ready || !slot || error || !checkTime())
      return false;
    ready = false;
    if (esp_ota_set_boot_partition(slot) != ESP_OK) {
      abort("Unable to select boot slot.");
      return false;
    }
    slot = nullptr;
    return true;
  }
  void service(bool healthy) {
    checkTime();
    if (!pending)
      return;
    // A delayed loop must not approve an image after the trial deadline.
    if (millis() >= 120000) {
      esp_ota_mark_app_invalid_rollback_and_reboot();
      return;
    }
    if (millis() >= 20000 && healthy &&
        esp_ota_mark_app_valid_cancel_rollback() == ESP_OK)
      pending = false;
  }
};
