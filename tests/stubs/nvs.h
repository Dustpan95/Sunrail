#pragma once
#include <cstring>
#include <string>
using String = std::string;
#define strlcpy testCopyString
inline void strlcpy(char *p, const char *s, size_t n) {
  strncpy(p, s, n - 1);
  p[n - 1] = 0;
}
static String saved, staged, blob, pendingBlob;
static bool writingBlob, writingWired, writingVE;
static String wiredRecord, veRecord, c6Record;
static bool writingC6;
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
inline int nvs_get_str(nvs_handle_t, const char *key, char *out, size_t *size) {
  const auto &record = strcmp(key, "v3wired")==0 ? wiredRecord : strcmp(key, "veonly")==0 ? veRecord : strcmp(key, "c6ve")==0 ? c6Record : saved;
  if (record.empty())
    return ESP_ERR_NVS_NOT_FOUND;
  if (out && (failRead || *size < record.size() + 1))
    return -1;
  *size = record.size() + 1;
  if (out)
    memcpy(out, record.c_str(), *size);
  return ESP_OK;
}
inline int nvs_set_str(nvs_handle_t, const char *key, const char *s) {
  ++writes;
  if (failSet)
    return -1;
  writingBlob = false;
  writingWired = strcmp(key, "v3wired")==0;
  writingC6 = strcmp(key, "c6ve")==0;
  writingVE = strcmp(key, "veonly")==0;
  staged = s;
  return ESP_OK;
}
inline int nvs_set_blob(nvs_handle_t, const char *, const void *data, size_t n) {
  ++writes;
  if (failSet) return -1;
  writingBlob = true;
  pendingBlob.assign(static_cast<const char *>(data), n);
  return ESP_OK;
}
inline int nvs_get_blob(nvs_handle_t, const char *, void *data, size_t *n) {
  if (blob.empty()) return ESP_ERR_NVS_NOT_FOUND;
  if (failRead || *n < blob.size()) return -1;
  *n = blob.size();
  memcpy(data, blob.data(), *n);
  return ESP_OK;
}
inline int nvs_commit(nvs_handle_t) {
  if (failCommit)
    return -1;
  if (writingBlob) blob = pendingBlob;
  else if(writingWired) wiredRecord = staged;
  else if(writingC6) c6Record = staged;
  else if(writingVE) veRecord = staged;
  else saved = staged;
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
