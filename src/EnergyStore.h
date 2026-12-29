#pragma once
#include "Energy.h"
#include <nvs.h>

// A separate, versioned NVS blob. Never rewrite configuration for metering.
struct EnergyStore {
  uint64_t attempted = 0;
  void load(Energy &meter) {
    nvs_handle_t h;
    auto rc = nvs_open("sunrail", NVS_READONLY, &h);
    if (rc == ESP_OK) {
      Ledger saved{};
      size_t len = sizeof saved;
      rc = nvs_get_blob(h, "energy1", &saved, &len);
      nvs_close(h);
      if (rc == ESP_OK && len == sizeof saved && saved.sane()) {
        // A clock and matching calendar rules are required before display.
        if (saved.zone == meter.totals.zone) {
          if (saved.sunday != meter.totals.sunday) {
            saved.week = {};
            saved.sunday = meter.totals.sunday;
            // 1970-01-01 was a Thursday. Keep all other periods intact.
            saved.weekId = saved.dayId - (saved.dayId + (saved.sunday ? 4 : 3)) % 7;
          }
          meter.totals = saved;
        }
        meter.pause();
        return;
      }
    }
    meter.storageError = rc != ESP_ERR_NVS_NOT_FOUND;
  }
  void save(Energy &meter, uint64_t now, bool shutdown = false) {
    if (!meter.dirty || (!shutdown && now - attempted < 900000)) return;
    attempted = now;
    nvs_handle_t h;
    bool ok = meter.totals.sane() && nvs_open("sunrail", NVS_READWRITE, &h) == ESP_OK;
    if (ok) {
      ok = nvs_set_blob(h, "energy1", &meter.totals, sizeof meter.totals) == ESP_OK &&
           nvs_commit(h) == ESP_OK;
      nvs_close(h);
    }
    meter.dirty = meter.storageError = !ok;
  }
};
