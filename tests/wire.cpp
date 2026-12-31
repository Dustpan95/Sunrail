#include "Acquisition.h"
#include <cassert>
#include <iostream>
#include <map>
#include <vector>
using std::string;
string response(uint16_t id, std::vector<uint8_t> payload, uint8_t flag = 0) {
  std::vector<uint8_t> bytes = {uint8_t(id), uint8_t(id >> 8), flag};
  bytes.insert(bytes.end(), payload.begin(), payload.end());
  uint8_t chk = 0x55 - 7;
  for (auto b : bytes)
    chk -= b;
  bytes.push_back(chk);
  string out = ":7";
  char pair[3];
  for (auto b : bytes) {
    snprintf(pair, 3, "%02X", unsigned(b));
    out += pair;
  }
  return out + "\n";
}
string battery(uint8_t cmd, std::vector<uint8_t> p) {
  string s;
  uint16_t chk = 0 - p.size();
  for (uint8_t x : {0xdd, int(cmd), 0, int(p.size())})
    s += char(x);
  for (auto x : p) {
    s += char(x);
    chk -= x;
  }
  s += char(chk >> 8);
  s += char(chk);
  s += char(0x77);
  return s;
}
void soak(const string &basic) {
  Serial1 = Serial2 = FakePort{};
  clockMs = UINT32_MAX - 3600000u;
  Acquisition a;
  std::map<uint16_t, string> replies;
  replies[1] = ":574419B\n"; // application 1.74
  replies[4] = ":156A05E\n";
  for (auto r : regs)
    replies[r.id] = response(r.id, std::vector<uint8_t>(r.width, 1));
  replies[0x0140] = response(0x0140,{0x74,0x60,0,0}); // history, panel current, BMS
  for (int i = 0x104f; i <= 0x106e; ++i)
    replies[i] = response(i, std::vector<uint8_t>(34));
  auto cells = battery(4, {13, 8, 13, 9, 13, 7, 13, 8});
  int outages = 0;
  for (uint32_t t = 0; t < 86400000u; t += 70) {
    clockMs += 70;
    a.tick(true);
    uint32_t phase = t % 3600000;
    if (phase >= 60000 && phase < 72000) {
      if (phase >= 71000) assert(!a.veOK() && !a.bmsOK());
      if (phase < 60070) ++outages;
      continue;
    }
    if (a.waiting) Serial2.input(replies.at(a.waiting));
    if (a.bCmd) Serial1.input(a.bCmd == 3 ? basic : cells);
    if (phase >= 80000) assert(a.veOK() && a.bmsOK());
  }
  assert(outages == 24 && a.ve.frames > 1100000 && a.jbd.frames > 120000);
  assert(a.ve.timeouts > 24 && a.jbd.timeouts > 24 && !a.ve.bad && !a.jbd.bad);
  assert(a.days[30].valid && a.bmsOK() && a.veOK());
  std::cout << "24 simulated hours, 24 outages and millis rollover: "
            << a.ve.frames << " VE.Direct and " << a.jbd.frames << " JBD frames.\n";
}
void independentLoss(const string &basic) {
  Serial1 = Serial2 = FakePort{};
  Acquisition a;
  clockMs = (1ULL << 32) - 70;
  a.tick(true);
  assert(a.bCmd == 3 && a.waiting == regs[0].id);
  Serial1.input(basic);
  Serial2.input(response(regs[0].id, {1, 1}));
  clockMs += 70;
  a.tick(true);
  assert(millis() == 0 && a.fresh(0) && a.bmsOK());
  DynamicJsonDocument d(6000);
  for (int i = 0; i < 36000; ++i) {
    // Two separate 21-minute outages. The other link must keep working.
    bool bmsDown = i < 18000;
    if (!bmsDown && a.bCmd)
      Serial1.input(a.bCmd == 3 ? basic : battery(4, {13, 1, 13, 2, 13, 3, 13, 4}));
    if (bmsDown && a.waiting)
      for (auto r : regs)
        if (r.id == a.waiting)
          Serial2.input(response(r.id, std::vector<uint8_t>(r.width, 1)));
    clockMs += 70;
    a.tick(true);
    if (i % 18000 > 300) {
      assert(a.bmsOK() != bmsDown && a.veOK() == bmsDown);
      if (i % 100 == 0) {
        a.live(d.to<JsonObject>());
        assert(!d.containsKey("load_w"));
      }
    }
  }
  assert(a.jbd.timeouts && a.ve.timeouts);
  // Losing today's anchor, then recovering with the same sequence, must
  // invalidate older offsets and cause a new MQTT history pass.
  std::vector<uint8_t> day(34);
  day[32] = 7;
  a.days[0].valid = a.days[1].valid = true;
  a.days[0].seq = 7;
  a.historyAt = clockMs - 130000;
  a.waiting = 0x1050;
  Serial2.input(response(0x1050, day));
  a.tick(true);
  assert(a.currentHistory() && !a.days[1].valid && a.historyEpoch == 1);
  std::cout << "Independent 21-minute serial outages and history recovery passed.\n";
}
int main() {
  char request[12];
  get(request, 0x0fff);
  assert(string(request) == ":7FF0F0040\n");
  Acquisition a;
  a.tick(true);
  assert(Serial2.sent == ":7BBED00A6\n");
  Serial2.input("VPV\t6000\r\n:7BXXX\n" + response(0xedbd, {10, 0}) +
                response(0xedbb, {0xd4, 0x0d}));
  a.tick(true);
  assert(a.samples[0].value == 35.4 && a.ve.bad == 1 && a.waiting == 0);
  clockMs += 70;
  a.tick(true);
  auto msg = response(0xedbc, {0x70, 0x65, 0, 0});
  auto broken = msg;
  broken[9] = 'F';
  Serial2.input(broken);
  a.tick(true);
  assert(a.waiting == 0xedbc && a.ve.bad == 2);
  Serial2.input(msg);
  a.tick(true);
  assert(a.samples[1].value == 259.68);
  // Simulate an identified 30 A charger before testing a rejected PV current GET.
  a.product=0xA056; a.firmware=0x4174; a.info=4;
  clockMs += 70;
  a.tick(true);
  Serial2.input(response(0xedbd, {}, 1));
  a.tick(true);
  assert(a.rejected == 1 && !a.fresh(2));
  DynamicJsonDocument doc(6000);
  a.live(doc.to<JsonObject>());
  assert(doc["pv_a"].isNull() && doc["pv_a_est"].as<double>() == 7.34);
  double temp;
  uint8_t neg[] = {0x0c, 0xfe};
  assert(decodeReg(regs[8], neg, 2, temp) && temp == -5);
  assert(!decodeReg(regs[8], neg, 1, temp));
  std::vector<uint8_t> day(34);
  day[1] = 125;
  day[32] = 10;
  day[18] = 92;
  day[14] = 33;
  a.waiting = 0x1050;
  Serial2.input(response(0x1050, day));
  a.tick(true);
  assert(a.days[0].wh == 1250 && a.days[0].bulk == 92 &&
         a.days[0].faults[0] == 33);
  a.days[1].valid = true;
  day[32] = 11;
  a.waiting = 0x1050;
  Serial2.input(response(0x1050, day));
  a.tick(true);
  assert(!a.days[1].valid && a.days[0].seq == 11);
  assert(!a.days[0].parse(day.data(), 33));
  clockMs = 800;
  a.tick(true);
  assert(Serial1.sent == string("\xDD\xA5\x03\x00\xFF\xFD\x77", 7));
  std::vector<uint8_t> p(25);
  p[0] = 5;
  p[1] = 0x21;
  p[2] = 0xfd;
  p[3] = 0x94;
  p[19] = 78;
  p[20] = 3;
  p[21] = 4;
  p[22] = 1;
  p[23] = 11;
  p[24] = 0xa5;
  auto valid = battery(3, p);
  string corrupt = valid;
  corrupt[6] ^= 1;
  Serial1.input(corrupt + valid);
  a.tick(true);
  assert(a.bmsOK() && a.jbd.bad == 1);
  assert(abs(a.pack.a + 6.2) < .001 && abs(a.pack.v - 13.13) < .001 &&
         a.pack.temps[0] == 25.0);
  clockMs += 650;
  a.tick(true);
  Serial1.input(battery(4, {13, 8, 13, 9, 13, 7, 13, 8}));
  a.tick(true);
  assert(a.pack.count == 4 && a.pack.mv[1] == 3337);
  a.battery(doc.to<JsonObject>());
  assert(doc["cells_mv"].size() == 4);
  clockMs += 160000;
  a.tick(true);
  assert(!a.bmsOK() && !a.fresh(0) && a.ve.timeouts > 0);
  a.battery(doc.to<JsonObject>());
  assert(doc["a"].isNull());
  for (int j = 0; j < NR; j++) {
    a.samples[j].at = clockMs;
    a.samples[j].flag = 0;
    a.samples[j].value = 100;
  }
  a.live(doc.to<JsonObject>());
  assert(!doc.overflowed() && measureJson(doc) < 2560);
  DynamicJsonDocument history(24000);
  a.totalLen = 34;
  a.summary(history.createNestedObject("total"));
  auto arr = history.createNestedArray("days");
  for (int i = 0; i < 31; i++) {
    a.days[i].valid = true;
    a.day(arr.createNestedObject(), i);
  }
  assert(!history.overflowed());
  for (int i = 0; i < 5000; i++) {
    uint16_t q = a.nextId();
    assert(q != 0x1030);
  }
  independentLoss(valid);
  soak(valid);
  std::cout << "VE.Direct and JBD tests passed. " << NR
            << " scalar register definitions.\n";
}
