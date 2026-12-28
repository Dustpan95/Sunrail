#pragma once
#include <cstring>
#include <string>
using String = std::string;
#define strlcpy testCopyString
inline void strlcpy(char *p, const char *s, size_t n) {
  strncpy(p, s, n - 1);
  p[n - 1] = 0;
}
static String saved, staged;
using nvs_handle_t = unsigned;
constexpr int ESP_OK = 0, ESP_ERR_NVS_NOT_FOUND = 1;
constexpr int NVS_READWRITE = 2, NVS_READONLY = 3;
static bool failOpen, failRead, failSet, failCommit, missingSpace;
static unsigned writes, handles;
inline int nvs_open(const char *, int mode, nvs_handle_t *h) {
  if (failOpen)
    return -1;
  if (mode == NVS_READONLY && missingSpace)
    return ESP_ERR_NVS_NOT_FOUND;
  *h = ++handles;
  return ESP_OK;
}
inline int nvs_get_str(nvs_handle_t, const char *, char *out, size_t *size) {
  if (saved.empty())
    return ESP_ERR_NVS_NOT_FOUND;
  if (out && (failRead || *size < saved.size() + 1))
    return -1;
  *size = saved.size() + 1;
  if (out)
    memcpy(out, saved.c_str(), *size);
  return ESP_OK;
}
inline int nvs_set_str(nvs_handle_t, const char *, const char *s) {
  ++writes;
  if (failSet)
    return -1;
  staged = s;
  return ESP_OK;
}
inline int nvs_commit(nvs_handle_t) {
  if (failCommit)
    return -1;
  saved = staged;
  return ESP_OK;
}
inline void nvs_close(nvs_handle_t) { --handles; }
inline uint32_t esp_random() {
  static uint32_t value = 100;
  return ++value;
}
struct LogStub {
  template <typename... T> void printf(T...) {}
} Serial;
