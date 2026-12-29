#pragma once
#include <ArduinoJson.h>
#include <cmath>
#include <ctime>

// The rolling window uses UTC minutes. Calendar periods use device local time.
static constexpr const char *zones[] = {
    "CST6CDT,M3.2.0/2,M11.1.0/2", "EST5EDT,M3.2.0/2,M11.1.0/2",
    "MST7MDT,M3.2.0/2,M11.1.0/2", "PST8PDT,M3.2.0/2,M11.1.0/2",
    "MST7", "AKST9AKDT,M3.2.0/2,M11.1.0/2", "HST10", "UTC0"};
constexpr int zoneCount = sizeof zones / sizeof *zones;
inline double hundredths(double x) { return round(x * 100) / 100; }

// Use a common bus voltage for charger and load. Positive pack amps charge.
struct Flow {
  double load, solar;
  double demand() const { return load > 0 ? load : 0; }
  double direct() const { return demand() < solar ? demand() : solar; }
};
struct Bucket {
  double dc = 0, ac = 0, solar = 0, direct = 0; // Wh
  uint64_t ms = 0;
  void add(const Bucket &delta) {
    dc += delta.dc;
    ac += delta.ac;
    solar += delta.solar;
    direct += delta.direct;
    ms += delta.ms;
  }
  bool sane() const {
    return ms <= 32ULL*86400000 && dc >= 0 && dc < 1e9 && solar >= 0 &&
           solar < 1e9 && ac >= 0 && ac <= dc && direct >= 0 &&
           direct <= dc && direct <= solar;
  }
  void report(JsonObject o, const char *key) const {
    if (!ms) { o[key] = nullptr; return; }
    auto b = o.createNestedObject(key);
    b["dc_wh"] = hundredths(dc);
    b["ac_est_wh"] = hundredths(ac);
    b["solar_bus_wh"] = hundredths(solar);
    b["solar_direct_wh"] = hundredths(direct);
    b["solar_self_pct"] = nullptr;
    if (solar > 0) b["solar_self_pct"] = hundredths(100 * direct / solar);
    b["metered_s"] = ms / 1000;
  }
};

// Keep the current minute and 60 preceding minutes. Compact floats keep the
// persistent record under 2 KiB. Calendar counters retain double precision.
struct Minute {
  float dc = 0, ac = 0, solar = 0, direct = 0;
  uint32_t ms = 0;
  uint16_t first = 60000, last = 0; // span within the minute, in ms
  Bucket portion(double f) const {
    Bucket b;
    b.dc = dc*f;
    b.ac = ac*f;
    b.solar = solar*f;
    b.direct = direct*f;
    b.ms = uint64_t(ms*f + 0.5);
    return b;
  }
  void add(const Bucket &d) {
    dc += d.dc;
    ac += d.ac;
    solar += d.solar;
    direct += d.direct;
    ms += d.ms;
  }
};

struct Ledger {
  Minute minutes[61]{};
  Bucket today, yesterday, week, month;
  int32_t minuteId = 0, dayId = 0, weekId = 0, monthId = 0;
  int32_t zone = 0, sunday = 1;
  bool sane() const {
    for (auto &m : minutes)
      if (m.ms > 65000 || m.last > 60000 || (m.ms && m.first >= m.last) || !m.portion(1).sane()) return false;
    return minuteId >= 28401120 && minuteId < 36000000 && dayId > 0 && weekId > 0 &&
           monthId > 0 && zone >= 0 && zone < zoneCount &&
           (sunday == 0 || sunday == 1) && today.sane() &&
           yesterday.sane() && week.sane() && month.sane();
  }
  Bucket rolling(uint64_t utc) const {
    Bucket sum;
    for (int i=0; i<=60; ++i) {
      const auto &m = minutes[(minuteId-i)%61];
      if (!m.ms) continue;
      uint32_t cut = utc % 60000;
      if (i == 60 && cut >= m.last) continue;
      double f = i == 60 && cut > m.first ? double(m.last-cut)/(m.last-m.first) : 1.0;
      sum.add(m.portion(f));
    }
    return sum;
  }
  void advance(int32_t id) {
    if (minuteId == id) return;
    for (int i=id; i>minuteId && id-i<61; --i) minutes[i%61] = {};
    minuteId = id;
    time_t utc = time_t(id) * 60;
    struct tm t{};
    localtime_r(&utc, &t);
    // Local noon lies on the same UTC date for all supported zones.
    int32_t date = (id/60 + 12 - t.tm_hour) / 24;
    int32_t start = date - (t.tm_wday + (sunday ? 0 : 6)) % 7;
    int32_t ym = (t.tm_year + 1900) * 100 + t.tm_mon + 1;
    if (date != dayId) {
      yesterday = date == dayId + 1 ? today : Bucket{};
      today = {};
    }
    if (weekId != start) week = {};
    if (monthId != ym) month = {};
    dayId = date;
    weekId = start;
    monthId = ym;
  }
  void integrate(Flow a, Flow b, int eff, uint64_t ms, uint16_t first, uint16_t last) {
    if (!ms || first >= last) return;
    double scale = ms / 7200000.0; // trapezoid, milliseconds to Wh
    Bucket delta;
    delta.dc = (a.demand()+b.demand()) * scale;
    delta.ac = delta.dc * (eff / 100.0);
    delta.solar = (a.solar+b.solar) * scale;
    delta.direct = (a.direct()+b.direct()) * scale;
    delta.ms = ms;
    auto &m = minutes[minuteId%61];
    if (!m.ms) m.first = first;
    m.last = last;
    m.add(delta);
    today.add(delta);
    week.add(delta);
    month.add(delta);
  }
};

static_assert(sizeof(Ledger) <= 1800, "Meter record exceeds budget");

struct Energy {
  Ledger totals;
  Flow prior{};
  uint64_t lastVe = 0, lastBms = 0, lastWall = 0, wall = 0;
  int efficiency = 90;
  bool dirty = false, storageError = false;

  void pause() { lastVe = lastBms = lastWall = 0; }
  // UTC milliseconds assign the calendar. Only monotonic elapsed time adds Wh.
  void sample(uint64_t utc, uint64_t ve, uint64_t bms, const Flow *now) {
    const uint64_t minuteMs = 60000;
    int32_t id = utc / minuteMs;
    if (utc < 1704067200000ULL || utc >= 2147483647000ULL || id < totals.minuteId) {
      wall = 0;
      pause();
      return;
    }
    wall = utc;
    if (!now) {
      pause();
      totals.advance(id);
      return;
    }
    // Frozen sensors never accrue usage. Wait for both readings to advance.
    if (ve == lastVe || bms == lastBms) {
      if (utc > lastWall + 3500 || utc < lastWall) { pause(); totals.advance(id); }
      else wall = lastWall; // report the latest complete pair until the next arrives
      return;
    }
    uint64_t end = ve > bms ? ve : bms;
    uint64_t start = lastVe > lastBms ? lastVe : lastBms;
    uint64_t dt = end-start, elapsed = utc-lastWall;
    bool continuous = start && dt && dt <= 3500 && ve-lastVe <= 3500 &&
        bms-lastBms <= 3500 && utc > lastWall && elapsed <= 3500 &&
        elapsed < dt+500 && dt < elapsed+500;
    if (continuous && id != totals.minuteId) {
      // Split a sample straddling a minute, including midnight, at the boundary.
      double f = double(id * minuteMs - lastWall) / elapsed;
      uint64_t before = uint64_t(dt*f + 0.5);
      Flow edge{prior.load + f*(now->load-prior.load),
                prior.solar + f*(now->solar-prior.solar)};
      totals.integrate(prior, edge, efficiency, before, lastWall%minuteMs, 60000);
      lastWall = id * minuteMs;
      prior = edge;
      dt -= before;
    }
    totals.advance(id);
    if (continuous) {
      totals.integrate(prior, *now, efficiency, dt, lastWall%minuteMs, utc%minuteMs);
      dirty = true;
    }
    prior = *now;
    lastVe = ve;
    lastBms = bms;
    lastWall = utc;
  }
  void live(JsonObject o, const Flow *flow) const {
    o["inverter_eff_pct"] = efficiency;
    o["load_ok"] = flow != nullptr;
    if (flow) {
      o["load_w"] = hundredths(flow->load); // signed v0.4 diagnostic
      o["dc_load_w"] = hundredths(flow->demand());
      o["ac_est_w"] = hundredths(flow->demand() * efficiency / 100);
      o["solar_direct_w"] = hundredths(flow->direct());
    } else {
      o["dc_load_w"] = nullptr;
      o["ac_est_w"] = nullptr;
      o["solar_direct_w"] = nullptr;
    }
  }
  void report(JsonObject o, const Flow *flow) const {
    live(o, flow);
    o["storage_error"] = storageError;
    o["clock_ok"] = wall != 0;
    o["zone_id"] = totals.zone;
    o["zone"] = zones[totals.zone];
    o["week_start"] = totals.sunday ? "Sunday" : "Monday";
    o["recording"] = wall && flow && lastWall && wall <= lastWall + 3500;
    if (!wall) return;
    o["utc"] = wall / 1000;
    time_t utc = wall / 1000;
    struct tm t{};
    localtime_r(&utc, &t);
    char local[24];
    if (strftime(local, sizeof local, "%Y-%m-%d %H:%M", &t)) o["local_time"] = local;
    totals.rolling(wall).report(o,"last_60m");
    totals.today.report(o,"today");
    totals.yesterday.report(o,"yesterday");
    totals.week.report(o,"week");
    totals.month.report(o,"month");
  }
};
