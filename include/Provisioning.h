#pragma once
#include <stdint.h>

namespace sunrail {
struct Provisioning {
  struct Actions {
    bool startAP = false, stopAP = false, reconnect = false;
    bool joined = false, lost = false;
  };
  bool online = false, attemptedAP = false;
  uint32_t down = 0, lastAttempt = 0, lastAP = 0;

  Actions step(uint32_t now, bool configured, bool connected, bool ap,
               bool maintenance) {
    Actions out;
    const bool station = configured && connected && !maintenance;
    out.joined = station && !online;
    out.lost = !station && online;
    online = station;
    if (station || out.lost)
      down = lastAttempt = now;
    if (station) {
      attemptedAP = false;
      out.stopAP = ap;
      return out;
    }
    // A failed AP start should neither exhaust the main loop nor leave the
    // user locked out of a maintenance session until the next power cycle.
    if (!ap && (maintenance || !configured || now - down >= 45000) &&
        (!attemptedAP || now - lastAP >= 5000)) {
      out.startAP = attemptedAP = true;
      lastAP = now;
    }
    if (configured && !maintenance && now - lastAttempt >= 30000) {
      lastAttempt = now;
      out.reconnect = true;
    }
    return out;
  }
};
} // namespace sunrail
