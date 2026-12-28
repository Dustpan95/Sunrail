#pragma once
#include "Protocol.h"
namespace sunrail {
constexpr size_t HeaderSize = 48, SlotSize = 0x140000;
constexpr uint32_t MaintenanceMs = 10 * 60 * 1000;
constexpr char Target[] = "SR-WROOM-V1!";
static_assert(sizeof(Target) == 13, "12 byte target");
inline bool openWindow(bool armed, uint32_t now, uint32_t start) {
  return armed && uint32_t(now - start) < MaintenanceMs;
}
inline bool slotPair(uint32_t from, size_t fromSize, uint32_t to, size_t toSize) {
  constexpr uint32_t first = 0x10000, second = first + SlotSize;
  return fromSize == SlotSize && toSize == SlotSize &&
         ((from == first && to == second) || (from == second && to == first));
}
inline bool validImage(const uint8_t *p, size_t n) {
  // ESP image header followed by a segment header and esp_app_desc_t.
  return n >= 36 && p[0] == 0xe9 && p[1] > 0 && p[1] <= 16 &&
         wire::le(p + 12) == 0 && p[23] == 1 &&
         wire::u32(p + 32) == 0xabcd5432u;
}
struct Envelope {
  uint32_t size = 0, received = 0;
  uint8_t digest[32] = {};
  bool start(const uint8_t *header, size_t len, size_t slot) {
    size = received = 0;
    if (len < HeaderSize + 36 || memcmp(header, Target, 12) ||
        !validImage(header + HeaderSize, len - HeaderSize))
      return false;
    uint32_t bytes = wire::u32(header + 12);
    if (bytes < 65536 || bytes > slot || bytes > SlotSize)
      return false;
    memcpy(digest, header + 16, sizeof digest);
    size = bytes;
    return true;
  }
  bool accept(size_t len) {
    if (!size || len > size - received)
      return false;
    received += len;
    return true;
  }
  bool complete(const uint8_t *actual) const {
    return size && received == size && memcmp(actual, digest, 32) == 0;
  }
};
} // namespace sunrail
