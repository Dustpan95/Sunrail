#pragma once
#include "UpdatePolicy.h"
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

// Override Arduino's immediate confirmation. On rollback-capable bootloaders,
// let the new app reach a working network and service loop first.
extern "C" bool verifyRollbackLater() { return true; }
struct Firmware {
  const esp_partition_t *slot = nullptr;
  esp_ota_handle_t handle = 0;
  mbedtls_sha256_context sha{};
  sunrail::Envelope image;
  const char *error = "Choose a Sunrail .sru file.";
  bool active = false, ready = false, pending = false;
  uint32_t lastByte = 0;
  void boot() {
    esp_ota_img_states_t state;
    pending = esp_ota_get_state_partition(esp_ota_get_running_partition(),
                                          &state) == ESP_OK &&
              state == ESP_OTA_IMG_PENDING_VERIFY;
  }
  void abort(const char *why) {
    if (active)
      esp_ota_abort(handle);
    mbedtls_sha256_free(&sha);
    ready = active = false;
    error = why;
    slot = nullptr;
  }
  void begin() {
    abort("No usable data received.");
    image = {};
    slot = esp_ota_get_next_update_partition(nullptr);
    if (!slot || slot == esp_ota_get_running_partition() || pending) {
      abort("No inactive slot or previous boot still pending.");
      return;
    }
    error = nullptr;
    lastByte = millis();
  }
  void write(const uint8_t *p, size_t len) {
    if (error || !len)
      return;
    lastByte = millis();
    if (!active) {
      if (!slot || !image.start(p, len, slot->size)) {
        abort("Wrong board, header or application size.");
        return;
      }
      if (esp_ota_begin(slot, image.size, &handle) != ESP_OK) {
        abort("Could not open inactive slot.");
        return;
      }
      active = true;
      mbedtls_sha256_init(&sha);
      if (mbedtls_sha256_starts_ret(&sha, 0) != 0) {
        abort("Digest init failed.");
        return;
      }
      p += sunrail::HeaderSize;
      len -= sunrail::HeaderSize;
    }
    if (!image.accept(len) || mbedtls_sha256_update_ret(&sha, p, len) != 0 ||
        esp_ota_write(handle, p, len) != ESP_OK)
      abort("Write failed or excess data.");
  }
  void finish() {
    if (!active || error)
      return;
    uint8_t actual[32];
    if (mbedtls_sha256_finish_ret(&sha, actual) != 0 ||
        !image.complete(actual)) {
      abort("Truncated package or digest mismatch.");
      return;
    }
    mbedtls_sha256_free(&sha);
    active = false;
    if (esp_ota_end(handle) != ESP_OK) {
      abort("ESP image validation failed.");
      return;
    }
    ready = true;
  }
  bool commit() {
    if (!ready || !slot || error)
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
    if ((active || ready) && millis() - lastByte > 30000)
      abort("Update timed out.");
    if (!pending)
      return;
    if (millis() > 20000 && healthy &&
        esp_ota_mark_app_valid_cancel_rollback() == ESP_OK)
      pending = false;
    if (pending && millis() > 120000)
      esp_ota_mark_app_invalid_rollback_and_reboot();
  }
};
