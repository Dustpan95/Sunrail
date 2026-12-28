#pragma once
#include <algorithm>
#include <cstring>
using String = std::string;
#define strlcpy testCopyString
inline void strlcpy(char *p, const char *s, size_t n) {
  strncpy(p, s, n - 1);
  p[n - 1] = 0;
}
static String saved;
inline uint32_t esp_random() { return 0x99887766u; }
struct Preferences {
  bool begin(const char *, bool) { return true; }
  void end() {}
  String getString(const char *, const char *) { return saved; }
  size_t putString(const char *, const String &s) {
    saved = s;
    return s.size();
  }
};
struct LogStub {
  template <typename... T> void printf(T...) {}
  void println(const char *) {}
} Serial;
