#pragma once
#include <cassert>
#include <vector>
using esp_ota_handle_t = int;
using esp_ota_img_states_t = int;
struct esp_partition_t {
  uint32_t address = 0x10000;
  uint32_t size = 0x140000;
};
static esp_partition_t liveSlot, spare{0x150000, 0x140000};
constexpr int ESP_OK = 0, ESP_OTA_IMG_PENDING_VERIFY = 1;
static unsigned erases;
static bool beginFails, confirmFails;
static bool begins = false, writeFails = false, validationFails = false,
            bootFails = false, selected = false, confirmed = false,
            rolledBack = false;
static std::vector<uint8_t> flash;
inline auto esp_ota_get_running_partition() { return &liveSlot; }
inline auto esp_ota_get_next_update_partition(void *) { return &spare; }
inline int esp_ota_get_state_partition(const esp_partition_t *, int *p) {
  *p = 1;
  return 0;
}
inline int esp_ota_begin(const esp_partition_t *part, size_t n, int *handle) {
  assert(!begins && part == &spare && n <= part->size);
  if (beginFails) return -1;
  ++erases;
  begins = true;
  flash.clear();
  *handle = 7;
  return 0;
}
inline int esp_ota_write(int h, const uint8_t *p, size_t n) {
  assert(begins && h == 7);
  if (writeFails)
    return -1;
  flash.insert(flash.end(), p, p + n);
  return 0;
}
inline int esp_ota_end(int) {
  assert(begins);
  begins = false;
  return validationFails ? -1 : 0;
}
inline void esp_ota_abort(int) {
  assert(begins);
  begins = false;
}
inline int esp_ota_set_boot_partition(const esp_partition_t *p) {
  assert(!begins && p == &spare);
  selected = !bootFails;
  return bootFails ? -1 : 0;
}
inline int esp_ota_mark_app_valid_cancel_rollback() {
  if (confirmFails) return -1;
  confirmed = true;
  return 0;
}
inline void esp_ota_mark_app_invalid_rollback_and_reboot() {
  rolledBack = true;
}
