#pragma once
#include "Config.h"
#include "Acquisition.h"
#include <atomic>
#include "Plant.h"

// Normally open dry contact. The timer callback runs independently of the
// web server, UART polling and MQTT task. No output state is saved in NVS.
struct Relay : Plant {
  bool deferred=false;
  std::atomic<bool> active{false};
  bool ready = false;
  uint64_t lastPulse = 0;
  void (*drive)(bool) = nullptr;
  bool (*oneShot)(unsigned) = nullptr;
  void release() {
    if (drive) drive(false);
    active = false;
  }
  // Only a timed release of an already closed contact creates a restart.
  // Never reconstruct a pending restart from NVS, wall time or broker state.
  bool resume = false, inside = false, clockOK = false;
  int64_t highMinute = -1;
  time_t lastUtc = 0;
  const char *scheduleState = "waiting_clock";
  void tick(const Config &cfg, const Acquisition &bus, time_t utc,
            bool synced, bool blocked) {
    if(!ready || cfg.relayMode!=1)return;
    if(shedNow && (active || resume)){
      release();resume=deferred=false;scheduleState="shed";log("load shed");return;
    }
    if(!cfg.schedule)return;
    if (utc==lastUtc && synced && clockOK && !blocked) return;
    struct tm local{};
    clockOK = synced && utc>=1704067200 && localtime_r(&utc,&local);
    if (!clockOK) {
      resume = false;
      lastUtc = 0;
      scheduleState = "waiting_clock";
      return;
    }
    int minute = local.tm_hour*60 + local.tm_min;
    int year = local.tm_year+1900-1;
    int64_t day = 365*year + year/4 - year/100 + year/400 + local.tm_yday;
    int64_t key = day*1440 + minute;
    // UTC remains monotonic over DST. Suppress the repeated local hour.
    bool jump = lastUtc && (utc < lastUtc-2 || utc-lastUtc>90);
    lastUtc = utc;
    if ((jump || blocked) && resume) {
      resume = false;
      scheduleState = "restart_cancelled";
    }
    if(blocked || jump)deferred=false;
    if (key<=highMinute && !deferred) return;
    if(key<highMinute)return;
    highMinute = key;
    const bool quiet = cfg.offMinute < cfg.onMinute ?
        minute>=cfg.offMinute && minute<cfg.onMinute :
        minute>=cfg.offMinute || minute<cfg.onMinute;
    bool enter = quiet && !inside;
    inside = quiet;
    if(!quiet)deferred=false;
    if ((enter || deferred) && active && !blocked) {
      if(cfg.plant.loadGuard && !unloaded){
        deferred=true;scheduleState="waiting_load";return;
      }
      if(cfg.plant.feedback && (!sensed || !confirmed)){
        deferred=false;scheduleState="feedback_blocked";return;
      }
      deferred=false;
      log("scheduled off");
      release();
      resume = !jump;
      scheduleState = resume ? "quiet" : "restart_cancelled";
    } else if (!quiet && resume) {
      resume = false;
      if ((cfg.plant.feedback && (!sensed || confirmed)) || shedNow ||
          blocked || bus.writing() || !cfg.bms || !bus.bmsOK() ||
          bus.pack.series!=4 || bus.pack.protect || bus.pack.fets>3 ||
          !(bus.pack.fets & 2) || bus.pack.soc<cfg.restartSoc || bus.pack.soc>100) {
        scheduleState = "restart_blocked";
        return;
      }
      log("scheduled on");
      drive(true);
      active = true;
      scheduleState = "armed";
    } else if (!strcmp(scheduleState,"waiting_clock") || (!quiet && !strcmp(scheduleState,"waiting_load"))) {
      scheduleState = active ? "armed" : "manual_off";
    }
  }
  bool operate(const Config &cfg, const char *op) {
    if (!ready || !cfg.relayMode) return false;
    if (cfg.relayMode==1) {
      if (!strcmp(op,"inverter.on") && !shedNow) { drive(true); active=true; }
      else if (!strcmp(op,"inverter.off")) release();
      else return false;
      resume = deferred = false;
      scheduleState = active ? "armed" : "manual_off";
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
    o["schedule"] = cfg.schedule;
    o["schedule_state"] = cfg.schedule ? scheduleState : "disabled";
    o["restart_pending"] = resume;
    o["off_minute"] = cfg.offMinute;
    o["on_minute"] = cfg.onMinute;
    o["restart_soc"] = cfg.restartSoc;
    if (cfg.schedule) o["synced"] = clockOK;
    if(cfg.plant.feedback && sensed)o["inverter_on"]=confirmed;else o["inverter_on"]=nullptr;
  }
};

enum class Outcome { Rejected, Accepted, Output, Read, PlantCommand };
inline Outcome dispatch(const char *op, const Config &cfg, Acquisition &bus,
                        Relay &relay, bool mqtt) {
  if (mqtt && !cfg.remote) return Outcome::Rejected;
#ifdef SUNRAIL_C6
  if (bus.receiveOnly && strcmp(op,"victron.read")) return Outcome::Rejected;
#endif
#ifdef SUNRAIL_VICTRON
  if (strcmp(op,"victron.enable") && strcmp(op,"victron.disable") &&
      strcmp(op,"victron.read")) return Outcome::Rejected;
#endif
  if (!strcmp(op,"plant.read"))return Outcome::Read;
  if (relay.command(op,cfg.plant,mqtt))return Outcome::PlantCommand;
  if (!strcmp(op,"victron.read") || !strcmp(op,"bms.read") ||
      !strcmp(op,"inverter.read")) return Outcome::Read;
#ifdef SUNRAIL_WIRED
  if(!strncmp(op,"inverter.",9) && relay.ioFault) return Outcome::Rejected;
#endif
  if(!strcmp(op,"inverter.on") && cfg.plant.shed &&
     (!bus.bmsOK() || bus.pack.protect || bus.pack.soc<=cfg.plant.reserve ||
      bus.pack.series!=4 || !(bus.pack.fets&2)))return Outcome::Rejected;
  if (bus.writing()) return Outcome::Rejected;
  if (!strncmp(op,"victron.limit.",14)) {
    const char *p = op+14;
    size_t n = strlen(p);
    if ((!mqtt || cfg.veWrite) && cfg.bms && bus.veOK() && bus.chargeAllowed(true) &&
        bus.pack.series==4 && bus.pack.fets<=3 && n>=1 && n<=2 && *p!='0' &&
        strspn(p,"0123456789")==n && bus.control.startLimit(atoi(p),cfg.limitCap,uptimeMs()))
      return Outcome::Accepted;
  } else if (!strcmp(op,"victron.enable") || !strcmp(op,"victron.disable")) {
    const bool on = !strcmp(op,"victron.enable");
    if ((!mqtt || cfg.veWrite) && bus.veOK() &&
        (!on || bus.chargeAllowed(cfg.bms)) && bus.control.start(on,uptimeMs()))
      return Outcome::Accepted;
  } else if (!strncmp(op,"bms.",4)) {
    if (!cfg.bms || !cfg.bmsWrite || !bus.bmsOK() || bus.pack.protect ||
        bus.pack.series!=4) return Outcome::Rejected;
    const char *profiles[] = {"bms.charge_only","bms.supply_only","bms.both_on"};
    for (int i=0; i<3; ++i)
      if (!strcmp(op,profiles[i]) && bus.fet.startProfile(i+1,uptimeMs()))
        return Outcome::Accepted;
    const char *actions[] = {"bms.charge_on","bms.charge_off",
                             "bms.discharge_on","bms.discharge_off"};
    for (int i=0; i<4; ++i)
      if (!strcmp(op,actions[i]) &&
          bus.fet.start(i<2 ? 1 : 2, !(i%2), uptimeMs()))
        return Outcome::Accepted;
  } else if ((!mqtt || cfg.relayWrite) && relay.operate(cfg,op))
    return Outcome::Output;
  return Outcome::Rejected;
}
