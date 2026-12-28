#pragma once
#include "Config.h"
#include "Acquisition.h"
#include <atomic>

// Normally open dry contact. The timer callback runs independently of the
// web server, UART polling and MQTT task. No output state is saved in NVS.
struct Relay {
  std::atomic<bool> active{false};
  bool ready = false;
  uint64_t lastPulse = 0;
  void (*drive)(bool) = nullptr;
  bool (*oneShot)(unsigned) = nullptr;
  void release() {
    if (drive) drive(false);
    active = false;
  }
  bool operate(const Config &cfg, const char *op) {
    if (!ready || !cfg.relayMode) return false;
    if (cfg.relayMode==1) {
      if (!strcmp(op,"inverter.on")) { drive(true); active=true; }
      else if (!strcmp(op,"inverter.off")) release();
      else return false;
      return true;
    }
    if (strcmp(op,"inverter.pulse") || active ||
        (lastPulse && uptimeMs()-lastPulse < uint32_t(cfg.pulseMs)+1000))
      return false;
    lastPulse = uptimeMs();
    active = true;
    drive(true);
    if (oneShot && oneShot(cfg.pulseMs)) return true;
    release();
    return false;
  }
  void report(const Config &cfg, JsonObject o) const {
    o["mode"] = cfg.relayMode;
    o["ready"] = ready;
    o["contact"] = active.load();
    o["pulse_ms"] = cfg.pulseMs;
    o["inverter_on"] = nullptr; // No remote status input.
  }
};

enum class Outcome { Rejected, Accepted, Output, Read };
inline Outcome dispatch(const char *op, const Config &cfg, Acquisition &bus,
                        Relay &relay, bool mqtt) {
  if (mqtt && !cfg.remote) return Outcome::Rejected;
  if (!strcmp(op,"victron.read") || !strcmp(op,"bms.read") ||
      !strcmp(op,"inverter.read")) return Outcome::Read;
  if (bus.writing()) return Outcome::Rejected;
  if (!strcmp(op,"victron.enable") || !strcmp(op,"victron.disable")) {
    const bool on = !strcmp(op,"victron.enable");
    if ((!mqtt || cfg.veWrite) && bus.veOK() &&
        (!on || bus.chargeAllowed(cfg.bms)) && bus.control.start(on,uptimeMs()))
      return Outcome::Accepted;
  } else if (!strncmp(op,"bms.",4)) {
    const char *actions[] = {"bms.charge_on","bms.charge_off",
                             "bms.discharge_on","bms.discharge_off"};
    for (int i=0; i<4; ++i)
      if (!strcmp(op,actions[i]) && cfg.bms && cfg.bmsWrite && bus.bmsOK() &&
          !bus.pack.protect && bus.pack.series==4 &&
          bus.fet.start(i<2 ? 1 : 2, !(i%2), uptimeMs()))
        return Outcome::Accepted;
  } else if ((!mqtt || cfg.relayWrite) && relay.operate(cfg,op))
    return Outcome::Output;
  return Outcome::Rejected;
}
