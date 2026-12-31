#pragma once
#include "Acquisition.h"

// A new challenge is issued only to an authenticated maintenance AP client.
// It never goes into MQTT, JSON exports, persistent settings or the URL.
struct CommandGate {
  uint32_t challenge = 0;
  uint64_t issuedAt = 0;
  bool current() const {
    return challenge && uptimeMs() - issuedAt < 30000;
  }
  uint32_t issue(const ChargerControl &c, bool local, uint32_t randomValue) {
    if (!local || c.busy() || (c.started && uptimeMs() - c.started < 5000))
      return 0;
    if (!current()) {
      challenge = randomValue;
      issuedAt = uptimeMs();
    }
    return challenge;
  }
  int submit(Acquisition &bus, bool local, bool bms, const char *body, size_t length) {
    if (!local) return 403;
#ifdef SUNRAIL_C6
    if (bus.receiveOnly) return 409;
#endif
    StaticJsonDocument<256> doc;
    if (length > 96 || deserializeJson(doc, body, length) ||
        !doc.is<JsonObject>() || doc.size() != 2 ||
        !doc["enable"].is<bool>() || !doc["challenge"].is<uint32_t>())
      return 400;
    const bool enable = doc["enable"];
    if (!current() || doc["challenge"].as<uint32_t>() != challenge ||
        !bus.veOK() || (enable && !bus.chargeAllowed(bms)) ||
        !bus.control.start(enable, uptimeMs()))
      return 409;
    challenge = 0;
    return 202;
  }
};
