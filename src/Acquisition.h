#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "Registers.h"
#include "VePolling.h"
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
#include "VeSettings.h"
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
  sunrail::VeSettings editor;
  unsigned editSlot=0;
  bool editBatteryOK(bool bms) const {
#ifdef SUNRAIL_VICTRON
    return !bms;
#else
    return bms && chargeAllowed(true) && pack.series==4 && pack.fets<=3 &&
           pack.v>=8 && pack.v<=14.6 && fresh(3) && fabs(pack.v-samples[3].value)<1;
#endif
  }
  BmsControl fet;
  bool identifyBms = false;
  bool writing() const { return control.busy() || fet.busy() || editor.busy(); }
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
  uint8_t lastRejectFlag = 0;
  uint32_t rejectCount[NR]{};
  // Unknown/unsupported GETs are remembered only for this attachment.
  // A timeout, invalid value or an empty history record never retires an ID.
  static_assert(NR<=64 && regs[FAST].id==0x0140, "Check poll mask and capability slot");
  uint64_t unsupported = 0;
  uint32_t unsupportedHistory = 0;
  uint64_t todayRequested = 0;
  bool haveCaps = false;
  uint32_t caps = 0;
  sunrail::VePolling policy() const { return {product,firmware,haveCaps,caps}; }
  uint16_t wireId(int j) const { return policy().physical(regs[j].id); }
  void resetDiscovery() {
    editor.cancel();
    haveCaps=false; caps=0; unsupported=0; unsupportedHistory=0;
    todayRequested=0;
  }
  bool pollable(int j) const {
    if (unsupported & (1ULL<<j)) return false;
    // Ask for capabilities before feature-dependent registers on a new link.
    if (info<3 && !haveCaps && (j>=FAST || j==2)) return false;
    return policy().allows(regs[j].id);
  }
  int registerFlag(int j) const {
#ifdef SUNRAIL_C6
    if (receiveOnly) return samples[j].flag;
#endif
    int f=samples[j].flag;
    if (f==-1 && product && policy().version() && info>=3 &&
        !policy().allows(regs[j].id)) return -4;
    return f;
  }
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
  void refresh(bool reprobe=false) {
    if (reprobe) resetDiscovery();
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
      if (firmware && firmware!=le(b+1)) resetDiscovery();
      firmware = le(b + 1);
      waiting = 0;
      return;
    }
    if (waiting == 4 && b[0] == 1) {
      const uint16_t id=wire::productId(b,n);
      if (product && product!=id) {
        resetDiscovery();
        for (auto &s:samples) s=Sample{};
        for (auto &day:days) day.valid=false;
        totalLen=0; historyAt=0;
      }
      product = id;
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
      lastRejectFlag = flag;
      if ((flag==1 || flag==2) && id>=0x104F && id<=0x106E)
        unsupportedHistory |= uint32_t(1)<<(id-0x104F);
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
      if (wireId(j) == id) {
        auto &s = samples[j];
        if (flag) {
          ++rejectCount[j];
          // Core link and fault readings must continue to age and recover.
          if ((flag==1 || flag==2) && (j>=FAST || j==2 || j==7 || j==8 || j==9))
            unsupported |= 1ULL<<j;
        }
        s.at = uptimeMs();
        s.flag = flag;
        if (!flag) {
          Reg reg=regs[j];
          if (id==0xED8D || id==0xED8F) reg.scale=-reg.scale;
          if (!decodeReg(reg,p,len,s.value)) s.flag=-2;
          else if (id==0x0140) { caps=uint32_t(s.value); haveCaps=true; }
        }
        break;
      }
  }
  uint16_t nextId() {
    // Fixed fast slots keep core telemetry fresh. Reuse an ineligible slot
    // for an eligible slow GET without delaying the next fast measurement.
    const int k=slot;
    slot=(slot+1)%14;
    if (k<FAST && pollable(k)) return wireId(k);
    if (k==10 && info<4) {
      const int i=info++;
      if (!i) return 1;
      if (i==1) return 4;
      if (i==2 && pollable(FAST)) {
        if (slow==FAST) ++slow;
        return 0x0140;
      }
      if (i==3 && policy().allows(0x104F) && !(unsupportedHistory & 1)) return 0x104F;
    }
    if (info>=3 && policy().allows(0x1050)) {
      if (k==11) {
        while (historyIndex<31) {
          const int day=historyIndex++;
          if (unsupportedHistory & (uint32_t(1)<<(day+1))) continue;
          if (!day) todayRequested=uptimeMs();
          return 0x1050+day;
        }
      }
      if (k==12 && historyIndex>=31 && !(unsupportedHistory & 2) &&
          uptimeMs()-todayRequested>30000) {
        todayRequested=uptimeMs();
        return 0x1050;
      }
    }
    if (k==13) {
      if (veOK() && info>=3) {
        if (!firmware) return 1;
        if (!product) return 4;
      }
      return 0;
    }
    for (int i=FAST;i<NR;i++) {
      const int j=slow++;
      if (slow>=NR) slow=FAST;
      if (pollable(j)) return wireId(j);
    }
    return 0;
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
      editor.cancel();
      control.valid(uptimeMs(),false);
      listenText();
      return; // no requests, identification, history polling or writes
    }
#endif
    control.valid(uptimeMs(), armed);
    const auto time=uptimeMs();
    if(editor.busy()){
      const bool expired=editor.inFlight && time-editor.sentAt>=400;
      if(!editor.valid(time,armed && veOK() && (!editor.saving||editBatteryOK(bmsEnabled))) && expired) {
        ++ve.timeouts;decoder.active=false;
      }
    }
    while (victronPort().available()) {
      int r = decoder.feed(victronPort().read());
      if (r < 0)
        ve.bad++;
      if (r != 1) continue;
      if(editor.inFlight) {
        auto *b=decoder.bytes;
        if(!editor.accepts(b,decoder.n))continue;
        ve.good();
        if(decoder.n>=5 && (b[0]==7||b[0]==8) && b[3]){
          ++rejected;lastReject=le(b+1);lastRejectFlag=b[3];
          for(int j=0;j<NR;j++)if(regs[j].id==lastReject)++rejectCount[j];
        }
        if(b[0]==7 && decoder.n>=5 && !b[3]) {
          // Also refresh the live view from a real GET, never a SET echo.
          for(int j=0;j<NR;j++)if(regs[j].id==editor.requestId){
            auto &s=samples[j];s.at=ve.last;
            s.flag=decodeReg(regs[j],b+4,decoder.n-5,s.value)?0:-2;
            break;
          }
        }
        editor.reply(b,decoder.n);
      } else if (control.inFlight) {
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
      resetDiscovery();
      totalLen = 0;
      for (auto &rec : days) rec.valid = false;
      for (auto &s : samples) s=Sample{};
    }
    hadLink = linked;
    if (now - lastRefresh >= 900000) refresh();
    if (waiting && now - sent > 300) {
      for (int j = 0; j < NR; j++)
        if (wireId(j) == waiting)
          samples[j].flag = -3;
      waiting = 0;
      ve.timeouts++;
      editor.cancel();
      decoder.active = false;
    }
    if (!waiting && !editor.inFlight && now - sent >= 70) {
      sent = now;
#if !defined(SUNRAIL_HELTEC) || defined(SUNRAIL_WIRED)
      if (editor.busy()) {
        // Preserve telemetry freshness even during a multi-field preflight.
        if(++editSlot%4==0) {
          static const int core[]={0,1,3,4,5,6,9};
          waiting=regs[core[(editSlot/4)%7]].id;
          char buf[12];get(buf,waiting);victronPort().print(buf);
        } else {
          auto req=editor.request(uptimeMs(),armed && veOK(),editBatteryOK(bmsEnabled));
          if(req){
            if(editor.phase==sunrail::VeSettings::Send){
              if(editor.target==sunrail::VeSettings::Limit)control.lastLimitWrite=uptimeMs();
              for(int j=FAST;j<NR;j++)if(regs[j].id==editor.requestId ||
                   editor.target==sunrail::VeSettings::Profile || editor.target==sunrail::VeSettings::ConfigV)
                samples[j].flag=-1;
            }
            victronPort().print(req);
          }
        }
        return;
      }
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
