#pragma once
#include "Acquisition.h"

struct Message {
  uint64_t queuedAt;
  unsigned session;
  char suffix[32], data[2560];

  bool prepare(const char *path, JsonDocument &doc, unsigned id) {
    if (doc.overflowed() || !doc.is<JsonObject>() ||
        strlen(path) >= sizeof suffix || measureJson(doc) >= sizeof data)
      return false;
    strcpy(suffix, path);
    serializeJson(doc, data, sizeof data);
    queuedAt = uptimeMs();
    session = id;
    return true;
  }
  bool current(unsigned id) const {
    // A queue reset can race a producer. Never replay an earlier session.
    return session == id && uptimeMs() - queuedAt < 3000;
  }
};

// Called only by the acquisition loop while the broker is online.
// The callback copies the serialized JSON into a bounded, nonblocking queue.
struct Telemetry {
  uint64_t fullAt = 0, last = 0, statusAt = 0, dayAt = 0, scanAt = 0;
  unsigned seen = 0;
  uint32_t epoch = 0;
  int day = 31;
  bool started = false;

  template <class Diagnostics, class Emit>
  void tick(Acquisition &bus, unsigned session, int period, bool bms,
            Diagnostics diag, Emit emit) {
    uint64_t t = uptimeMs();
    bool start = !started || seen != session;
    started = true;
    seen = session;
    bool liveDue = start || t - last >= uint32_t(period) * 1000;
    bool statusDue = start || t - statusAt >= 30000;
    if (liveDue) {
      last = t;
      DynamicJsonDocument d(4608);
      bus.live(d.to<JsonObject>());
      d["ms"] = millis();
      emit("victron/live", d);
      if (bms) {
        bus.battery(d.to<JsonObject>());
        d["ms"] = millis();
        emit("bms/live", d);
        bus.totals(d.to<JsonObject>());
        emit("energy", d);
      }
    }
    if (statusDue) {
      statusAt = t;
      DynamicJsonDocument d(4096);
      diag(d.to<JsonObject>());
      emit("diagnostics", d);
      if (bus.totalLen && bus.veOK()) {
        bus.summary(d.to<JsonObject>());
        emit("victron/total", d);
      }
    }
    if (start || epoch != bus.historyEpoch || t - scanAt >= 900000) {
      epoch = bus.historyEpoch;
      day = 0;
      scanAt = t;
    }
    // Leave the five-slot queue unchanged. On a full snapshot defer history
    // briefly to let the network task drain the queue.
    if (liveDue && statusDue && bms && bus.totalLen && bus.veOK()) fullAt = t;
    if (t - fullAt < 250) return;
    if (day >= 31 || !bus.veOK() || !bus.currentHistory() || t - dayAt < 1500)
      return;
    // Wait for slow reads, then skip unsupported days without blocking later ones.
    while (day < 31 && !bus.days[day].valid && t - scanAt >= 65000)
      ++day;
    if (day == 31 || !bus.days[day].valid)
      return;
    dayAt = t;
    DynamicJsonDocument d(1536);
    bus.day(d.to<JsonObject>(), day);
    char path[32];
    snprintf(path, sizeof path, "victron/history/%02d", day);
    if (emit(path, d))
      ++day;
  }
};
