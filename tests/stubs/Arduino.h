#pragma once
#include <cmath>
#include <deque>
#include <stdint.h>
#include <string>
using std::abs;
using std::round;
static uint64_t clockMs = 100;
inline int64_t esp_timer_get_time() { return clockMs * 1000; }
inline uint32_t millis() { return clockMs; }
struct FakePort {
  std::deque<uint8_t> rx;
  std::string sent;
  int available() { return rx.size(); }
  uint8_t read() {
    auto ch = rx.front();
    rx.pop_front();
    return ch;
  }
  void print(const char *s) { sent = s; }
  void write(const uint8_t *p, size_t n) {
    sent.assign(reinterpret_cast<const char *>(p), n);
  }
  void input(const std::string &s) { rx.insert(rx.end(), s.begin(), s.end()); }
};
static FakePort Serial1, Serial2;
