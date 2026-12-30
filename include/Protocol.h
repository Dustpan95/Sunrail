#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Wire formats only. Kept independent of Arduino so corrupted bus traffic can
// be exercised by the same tests on a development machine and in CI.
namespace wire {
inline uint16_t le(const uint8_t *p) { return p[0] | uint16_t(p[1]) << 8; }
inline uint32_t u32(const uint8_t *p) {
  return le(p) | uint32_t(le(p + 2)) << 16;
}
inline uint16_t be(const uint8_t *p) { return p[1] | uint16_t(p[0]) << 8; }
inline void get(char (&s)[12], uint16_t id) {
  unsigned lo = id & 255, hi = id >> 8;
  snprintf(s, sizeof s, ":7%02X%02X00%02X\n", lo, hi,
           (0x55 - 7 - lo - hi) & 255);
}
struct Hex {
  uint8_t bytes[96] = {};
  int n = 0, half = -1;
  bool active = false;
  // 1 = validated frame, 0 = incomplete or unrelated TEXT, -1 = bad frame.
  int feed(uint8_t c) {
    if (c == ':') {
      active = true;
      n = 0;
      half = -1;
      return 0;
    }
    if (!active)
      return 0;
    if (c == '\n') {
      active = false;
      if (n < 2 || half != -1)
        return -1;
      uint8_t sum = 0;
      for (int j = 0; j < n; j++)
        sum += bytes[j];
      return sum == 0x55 ? 1 : -1;
    }
    int h = c >= '0' && c <= '9'   ? c - '0'
            : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                   : -1;
    if (h < 0 || n >= int(sizeof bytes)) {
      active = false;
      return -1;
    }
    if (!n)
      bytes[n++] = h;
    else if (half < 0)
      half = h;
    else {
      bytes[n++] = (half << 4) | h;
      half = -1;
    }
    return 0;
  }
};
// RspDone for :4 after checksum validation. The Victron HEX manual shows
// the short little-endian form. Some controllers frame a PID as 00 LL HH FF.
// Do not scan arbitrary payloads looking for a familiar product ID.
inline uint16_t productId(const uint8_t *b, int n) {
  if (n < 4 || b[0] != 1) return 0;
  if (n == 4) return le(b + 1);
  if (n == 6 && b[1] == 0 && b[4] == 0xff) return le(b + 2);
  return 0;
}
struct Jbd {
  uint8_t bytes[135] = {};
  size_t n = 0;
  int feed(uint8_t c) {
    if (!n && c != 0xdd)
      return 0;
    bytes[n++] = c;
    if (n < 4)
      return 0;
    size_t len = bytes[3];
    if (len > 128) {
      n = 0;
      return -1;
    }
    if (n < 7 + len)
      return 0;
    n = 0;
    uint16_t check = be(bytes + 4 + len);
    for (size_t k = 2; k < 4 + len; k++)
      check += bytes[k];
    return c == 0x77 && !check && bytes[2] == 0 ? 1 : -1;
  }
};
struct Pack {
  float v = 0, a = 0, remaining = 0, capacity = 0, temps[16] = {};
  uint16_t cycles = 0, protect = 0, mv[32] = {};
  uint32_t balance = 0;
  uint8_t soc = 0, fets = 0, ntc = 0, count = 0, series = 0;
  bool parse(uint8_t cmd, const uint8_t *p, size_t len) {
    if (cmd == 4) {
      if (!len || len % 2 || len > 64)
        return false;
      count = len / 2;
      for (int j = 0; j < count; j++)
        mv[j] = be(p + 2 * j);
      return true;
    }
    if (cmd != 3 || len < 23 || p[22] > 16 || len < size_t(23 + 2 * p[22]) ||
        p[19] > 100)
      return false;
    v = be(p) / 100.f;
    a = int16_t(be(p + 2)) / 100.f;
    remaining = be(p + 4) / 100.f;
    capacity = be(p + 6) / 100.f;
    cycles = be(p + 8);
    balance = be(p + 12) | (uint32_t(be(p + 14)) << 16);
    protect = be(p + 16);
    soc = p[19];
    fets = p[20];
    series = p[21];
    ntc = p[22];
    for (int j = 0; j < ntc; j++)
      temps[j] = (int(be(p + 23 + 2 * j)) - 2731) / 10.f;
    return true;
  }
};
struct Day {
  bool valid = false;
  uint32_t wh = 0, peak = 0;
  uint16_t seq = 0, bulk = 0, absorb = 0, fl = 0, vmax = 0, vmin = 0, pvmax = 0,
           imax = 0;
  uint8_t faults[4] = {};
  bool parse(const uint8_t *p, int len) {
    if (len != 34 || p[0] != 0 || le(p + 32) > 364 || u32(p + 1) == 0xffffffffu)
      return false;
    wh = u32(p + 1) * 10;
    vmax = le(p + 9);
    vmin = le(p + 11);
    memcpy(faults, p + 14, 4);
    bulk = le(p + 18);
    absorb = le(p + 20);
    fl = le(p + 22);
    peak = u32(p + 24);
    imax = le(p + 28);
    pvmax = le(p + 30);
    seq = le(p + 32);
    valid = true;
    return true;
  }
};
} // namespace wire
