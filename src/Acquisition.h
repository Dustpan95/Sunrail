#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "Registers.h"
#ifdef SUNRAIL_C6
#include "VeText.h"
#endif
#include "BuildProfile.h"

// UART0 remains the local serial bridge. The C6 has only two HP UARTs.
// Serial2 on that chip is a low-power UART with different pin constraints.
#ifdef SUNRAIL_C6
inline decltype(Serial1) &victronPort() { return Serial1; }
#else
inline decltype(Serial2) &victronPort() { return Serial2; }
#endif
#include "Energy.h"
#include "ChargerControl.h"
#include "BmsControl.h"
using namespace wire;
// A disconnected sensor may stay offline for more than one millis() cycle.
// Use monotonic 64-bit time for sample age, keeping short poll timers 32-bit.
inline uint64_t uptimeMs() { return esp_timer_get_time() / 1000ULL; }
struct Sample {
  double value = 0;
  uint64_t at = 0;
  int flag = -1; // -1 waiting, -2 no value, -3 timeout, positive = VE flags
};
struct Link {
  uint32_t frames = 0, bad = 0, timeouts = 0;
  uint64_t last = 0;
  void good() {
    last = uptimeMs();
    frames++;
  }
  void report(JsonObject o) {
    o["frames"] = frames;
    o["bad"] = bad;
    o["timeouts"] = timeouts;
    if (last)
      o["age_ms"] = uptimeMs() - last;
  }
};
struct Acquisition {
  Link ve, jbd;
  Energy energy;
  ChargerControl control;
  BmsControl fet;
  bool identifyBms = false;
  bool writing() const { return control.busy() || fet.busy(); }
  bool chargeAllowed(bool bms) const {
    return !bms || (bmsOK() && !pack.protect && (pack.fets & 1));
  }
  void settingSample(uint16_t id, int raw) {
    for (int j = 0; j < NR; ++j)
      if (regs[j].id == id) {
        samples[j].value = id==0xEDF0 ? raw/10.0 : raw;
        samples[j].flag = raw < 0 ? -1 : 0;
        samples[j].at = uptimeMs();
      }
  }
#ifdef SUNRAIL_C6
  bool receiveOnly=true;
  sunrail::VeText text;
  void listenText(){
    while(victronPort().available()){
      const int r=text.feed(victronPort().read());
      if(r<0) ++ve.bad;
      if(r!=1) continue;
      const auto &b=text.block;
      if(b.pid && b.pid!=product) {
        if(product) for(auto &s:samples) s=Sample{};
        product=b.pid; firmware=0;
      }
      if(b.fw) firmware=b.fw;
      if(!b.seen) continue;
      ve.good();
      for(int i=0;i<17;++i) if(b.seen & (1u<<i)) {
        const int scale=(i==0 || i==3 || i==4) ? 1000 :
                        (i==11 || i==13 || i==16) ? 100 : 1;
        samples[i]={double(b.raw[i])/scale,ve.last,0};
      }
    }
  }
#endif
  Hex decoder;
  Jbd parser;
  Pack pack;
  Day days[31];
  Sample samples[NR];
  uint32_t bmsSent = 0, sent = 0, blocked = 0, lastRefresh = 0;
  uint64_t cellsAt = 0, historyAt = 0, lastBasic = 0;
  uint32_t historyEpoch = 0;
  uint8_t bCmd = 0;
  uint16_t waiting = 0, product = 0, firmware = 0;
  int slot = 0, slow = FAST, historyIndex = 0, info = 0;
  bool hadLink = false;
  uint32_t rejected = 0;
  uint16_t lastReject = 0;
  uint8_t total[34] = {};
  int totalLen = 0;

  bool fresh(int j) const {
    const auto &s = samples[j];
    return !s.flag && uptimeMs() - s.at < (j < FAST ? 8000u : 150000u);
  }
  bool bmsOK() const { return lastBasic && uptimeMs() - lastBasic < 6000; }
  bool veOK() const { return fresh(0) && fresh(1) && fresh(3) && fresh(4); }
  bool currentHistory() const {
    return days[0].valid && uptimeMs() - historyAt < 120000;
  }
  void refresh() {
    historyIndex = 0;
    info = 0;
    lastRefresh = millis();
  }
  void reply() {
    auto *b = decoder.bytes;
    int n = decoder.n;
    if (!waiting)
      return;
    if (waiting == 1 && b[0] == 5 && n == 4) {
      firmware = le(b + 1);
      waiting = 0;
      return;
    }
    if (waiting == 4 && b[0] == 1) {
      product = wire::productId(b, n);
      waiting = 0;
      return;
    }
    if (n < 5 || b[0] != 7 || le(b + 1) != waiting)
      return;
    uint16_t id = waiting;
    waiting = 0;
    uint8_t flag = b[3], *p = b + 4;
    int len = n - 5;
    ve.good();
    if (flag) {
      rejected++;
      lastReject = id;
    }
    if (id >= 0x1050 && id <= 0x106e) {
      Day &d = days[id - 0x1050];
      if (flag) {
        d.valid = false;
        return;
      }
      Day tmp;
      if (!tmp.parse(p, len)) {
        ve.bad++;
        return;
      }
      // Never label yesterday's cached record as today after a rollover.
      if (id == 0x1050) {
        if (!days[0].valid || days[0].seq != tmp.seq ||
            uptimeMs() - historyAt >= 120000) {
          ++historyEpoch;
          for (auto &rec : days)
            rec.valid = false;
          historyIndex = 1;
        }
        historyAt = uptimeMs();
      }
      d = tmp;
      return;
    }
    if (id == 0x104f) {
      if (!flag && (len == 19 || len == 34)) {
        memcpy(total, p, len);
        totalLen = len;
      } else
        totalLen = 0;
      return;
    }
    for (int j = 0; j < NR; j++)
      if (regs[j].id == id) {
        auto &s = samples[j];
        s.at = uptimeMs();
        s.flag = flag;
        if (!flag && !decodeReg(regs[j], p, len, s.value))
          s.flag = -2;
        break;
      }
  }
  uint16_t nextId() {
    // Ordinary polling is read-only. Manual transactions run between polls.
    int k = slot;
    slot = (slot + 1) % 14;
    if (k < FAST)
      return regs[k].id;
    if (k == 10 && info < 3) {
      int i = info++;
      return i == 0 ? 1 : i == 1 ? 4 : 0x104f;
    }
    if (k == 11 && historyIndex < 31)
      return 0x1050 + historyIndex++;
    if (k == 12 && uptimeMs() - historyAt > 30000 && historyIndex >= 31)
      return 0x1050;
    if (k == 13) {
      if (veOK() && info >= 3) {
        if (!firmware) return 1;
        if (!product) return 4;
      }
      return 0;
    }
    int j = slow++;
    if (slow >= NR)
      slow = FAST;
    return regs[j].id;
  }
  bool flowReading(Flow &flow) const {
    if (!fresh(3) || !fresh(4) || !bmsOK() || pack.v <= 0 ||
        abs(int64_t(lastBasic) - int64_t(samples[4].at)) >= 2500)
      return false;
    flow = {(samples[4].value - pack.a) * pack.v, samples[4].value * pack.v};
    return true;
  }
  void meterTick(uint64_t utcMs) {
    Flow flow;
    energy.sample(utcMs, samples[4].at, lastBasic, flowReading(flow) ? &flow : nullptr);
  }
  void totals(JsonObject o) const {
    Flow flow;
    energy.report(o, flowReading(flow) ? &flow : nullptr);
  }
  void tick(bool bmsEnabled, bool armed = false) {
#if defined(SUNRAIL_HELTEC) && !defined(SUNRAIL_WIRED)
    armed=false;
    fet.valid(uptimeMs(),false);
#elif defined(SUNRAIL_VICTRON)
    bmsEnabled=false;
    fet.valid(uptimeMs(),false);
#else
    fet.valid(uptimeMs(), armed && bmsEnabled);
    tickBattery(bmsEnabled, millis());
#endif
#ifdef SUNRAIL_C6
    if(receiveOnly) {
      control.valid(uptimeMs(),false);
      listenText();
      return; // no requests, identification, history polling or writes
    }
#endif
    control.valid(uptimeMs(), armed);
    while (victronPort().available()) {
      int r = decoder.feed(victronPort().read());
      if (r < 0)
        ve.bad++;
      if (r != 1) continue;
      if (control.inFlight) {
        uint16_t id = control.id();
        int mode = control.reply(decoder.bytes, decoder.n);
        if (mode >= 0) settingSample(id,mode);
      } else
        reply();
    }
    uint32_t now = millis();
    // Frequently the USB setup happens long before the MPPT is plugged in.
    // Retry discovery on recovery rather than waiting for the 15-min refresh.
    const bool linked = veOK();
    if (linked && !hadLink) refresh();
    if (!linked && hadLink) {
      product = firmware = 0;
      totalLen = 0;
      for (auto &rec : days) rec.valid = false;
      for (int i=FAST; i<NR; ++i) samples[i].flag = -1;
    }
    hadLink = linked;
    if (now - lastRefresh >= 900000) refresh();
    if (waiting && now - sent > 300) {
      for (int j = 0; j < NR; j++)
        if (regs[j].id == waiting)
          samples[j].flag = -3;
      waiting = 0;
      ve.timeouts++;
      decoder.active = false;
    }
    if (!waiting && now - sent >= 70) {
      sent = now;
#if !defined(SUNRAIL_HELTEC) || defined(SUNRAIL_WIRED)
      if (control.busy()) {
        char buf[12];
        auto request = control.request(uptimeMs(), armed && veOK(),
                                       chargeAllowed(bmsEnabled) && (!control.limit ||
                                       (bmsEnabled && pack.series==4 && pack.fets<=3)), buf);
        if (request) {
          if (control.step == ChargerControl::Write) settingSample(control.id(),-1);
          victronPort().print(request);
        }
        return;
      }
#endif
      waiting = nextId();
      if (waiting == 1)
        victronPort().print(":154\n");
      else if (waiting == 4)
        victronPort().print(":451\n");
      else if (waiting) {
        char req[12];
        get(req, waiting);
        victronPort().print(req);
      }
    }
  }
#ifndef SUNRAIL_VICTRON
  void tickBattery(bool bmsEnabled, uint32_t now) {
    if (!bmsEnabled)
      return;
    while (Serial1.available()) {
      int r = parser.feed(Serial1.read());
      if (r < 0)
        jbd.bad++;
      if (r == 1) {
        uint8_t *b = parser.bytes;
        if (!bCmd && fet.busy()) {
          if (fet.reply(Serial1,b,pack,uptimeMs())) {
            jbd.good();
            lastBasic = fet.busy() ? 0 : uptimeMs();
          }
        } else
        if (bCmd==5 && b[1]==5) {
          fet.identify(b+4,b[3]);
          bCmd = 0;
        } else if (b[1] == bCmd && pack.parse(b[1], b + 4, b[3])) {
          jbd.good();
          if (bCmd == 3)
            lastBasic = uptimeMs();
          else
            cellsAt = uptimeMs();
          bCmd = 0;
        } else
          jbd.bad++;
      }
    }
    if (fet.busy()) {
      if (bCmd && now-bmsSent < 650) return;
      if (bCmd) { bCmd=0; ++jbd.timeouts; }
      if (!fet.sent) parser.n = 0;
      fet.service(Serial1, uptimeMs());
      bmsSent = now;
      return;
    }
    if (now - bmsSent >= 650) {
      if (bCmd)
        jbd.timeouts++;
      parser.n = 0;
      bmsSent = now;
      bCmd = identifyBms && lastBasic ? 5 : ((blocked++ % 2) ? 4 : 3);
      if (bCmd == 5) identifyBms = false;
      uint8_t request[] = {0xdd, 0xa5, bCmd, 0, 0xff, uint8_t(256 - bCmd),
                           0x77};
      Serial1.write(request, sizeof request);
    }
  }
#endif
  void live(JsonObject o) {
    o["ok"] = veOK();
    for (int i = 0; i < NR; i++) {
      if (fresh(i))
        o[regs[i].key] = samples[i].value;
      else
        o[regs[i].key] = nullptr;
    }
    if (fresh(3) && fresh(4)) {
      double watts = samples[3].value * samples[4].value;
      o["out_w"] = round(watts * 100) / 100;
      if (fresh(1) && samples[1].value >= 10)
        o["eff_pct"] = round(1000 * watts / samples[1].value) / 10;
    }
    Flow flow;
    energy.live(o, flowReading(flow) ? &flow : nullptr);
    if (!fresh(2) && fresh(0) && fresh(1) && samples[0].value > 1)
      o["pv_a_est"] = round(100 * samples[1].value / samples[0].value) / 100;
  }
  void battery(JsonObject o) {
    o["ok"] = bmsOK();
    if (*fet.model) o["model"] = fet.model;
    if (!bmsOK())
      return;
    o["v"] = pack.v;
    o["a"] = pack.a;
    o["soc"] = pack.soc;
    o["remaining_ah"] = pack.remaining;
    o["capacity_ah"] = pack.capacity;
    o["cycles"] = pack.cycles;
    o["protect"] = pack.protect;
    o["balance"] = pack.balance;
    o["fets"] = pack.fets;
    o["series"] = pack.series;
    auto temps = o.createNestedArray("temps_c");
    for (int i = 0; i < pack.ntc; i++)
      temps.add(pack.temps[i]);
    auto cells = o.createNestedArray("cells_mv");
    if (cellsAt && uptimeMs() - cellsAt < 6000 && pack.count == pack.series)
      for (int i = 0; i < pack.count; i++)
        cells.add(pack.mv[i]);
  }
  void day(JsonObject o, int i) {
    auto &d = days[i];
    o["offset"] = i;
    o["valid"] = d.valid;
    if (!d.valid)
      return;
    o["seq"] = d.seq;
    o["wh"] = d.wh;
    o["peak_w"] = d.peak;
    o["max_v"] = d.vmax * .01;
    o["min_v"] = d.vmin * .01;
    o["max_pv_v"] = d.pvmax * .01;
    o["max_a"] = d.imax * .1;
    o["bulk"] = d.bulk;
    o["absorb"] = d.absorb;
    o["float"] = d.fl;
    auto faults = o.createNestedArray("errors");
    for (auto f : d.faults)
      faults.add(f);
  }
  void summary(JsonObject o) {
    if (!totalLen)
      return;
    o["max_pv_v"] = le(total + 14) * .01;
    o["max_v"] = le(total + 16) * .01;
    if (totalLen == 34)
      o["min_v"] = le(total + 19) * .01;
    o["days"] = total[18];
    o["system_kwh"] = u32(total + 10) * .01;
    o["user_kwh"] = u32(total + 6) * .01;
    auto f = o.createNestedArray("errors");
    for (int i = 2; i <= 5; i++)
      f.add(total[i]);
  }
};
