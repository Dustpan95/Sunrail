#include "Telemetry.h"
#include <algorithm>
#include <cassert>
#include <deque>
#include <iostream>
#include <string>

// Use the firmware scheduler and serializer with a five-entry queue and a
// simulated consumer. No sockets, credentials or physical hardware required.
struct Broker {
  Telemetry tx;
  std::deque<Message> queue;
  unsigned session = 1, refused = 0;
  size_t longest = 0;
  bool online = true;

  void poll(Acquisition &bus, bool bms = true) {
    if (!online)
      return;
    tx.tick(bus, session, 1, bms, [](JsonObject d) { d["mqtt"] = true; },
            [&](const char *topic, JsonDocument &d) {
              Message m{};
              assert(m.prepare(topic, d, session));
              longest = std::max(longest, strlen(m.data));
              if (queue.size() >= 5) {
                refused++;
                return false;
              }
              queue.push_back(m);
              return true;
            });
  }
  void receive(const char *topic, bool ok = true) {
    assert(!queue.empty());
    const Message m = queue.front();
    queue.pop_front();
    if (strcmp(m.suffix, topic))
      std::cerr << "Expected " << topic << ", got " << m.suffix << " at "
                << clockMs << "\n";
    assert(m.current(session) && !strcmp(m.suffix, topic));
    DynamicJsonDocument doc(12288);
    assert(!deserializeJson(doc, m.data));
    if (doc.containsKey("ok")) {
      assert(doc["ok"] == ok);
      assert(doc["ms"].as<uint32_t>() == millis());
      if (!ok) {
        assert(doc["pv_v"].isNull() && doc["a"].isNull());
        assert(!doc.containsKey("load_w"));
      }
    }
  }
};
void fresh(Acquisition &bus) {
  for (int j = 0; j < NR; j++) {
    auto &s = bus.samples[j];
    s.at = uptimeMs();
    s.flag = 0;
    s.value = 123.45;
  }
  bus.lastBasic = bus.cellsAt = uptimeMs();
  bus.jbd.good();
  bus.ve.good();
}
int main() {
  const uint64_t cycle = 1ULL << 32;
  clockMs = cycle - 1000;
  Acquisition bus;
  Broker broker;
  bus.pack.series = bus.pack.count = 32;
  bus.pack.ntc = 16;
  for (auto &v : bus.pack.mv)
    v = 4200;
  for (auto &v : bus.pack.temps)
    v = -12.3f;
  bus.totalLen = 34;
  bus.historyAt = clockMs;
  for (auto &day : bus.days)
    day.valid = true;
  fresh(bus);
  broker.poll(bus);
  assert(broker.queue.size() == 5);
  broker.receive("victron/live");
  broker.receive("bms/live");
  broker.receive("energy");
  broker.receive("diagnostics");
  broker.receive("victron/total");
  clockMs += 250;
  broker.poll(bus);
  broker.receive("victron/history/00");

  clockMs += 749;
  broker.poll(bus);
  assert(broker.queue.empty());
  ++clockMs;
  assert(millis() == 0 && bus.veOK() && bus.bmsOK());
  fresh(bus);
  assert(bus.veOK() && bus.bmsOK());
  broker.poll(bus);
  broker.receive("victron/live");
  broker.receive("bms/live");
  broker.receive("energy");

  // No consumer drains the queue. Serial sampling must remain independent.
  for (int i = 0; i < 10; i++) {
    clockMs += 1000;
    fresh(bus);
    broker.poll(bus);
  }
  assert(bus.veOK() && broker.queue.size() == 5 && broker.refused);
  assert(!broker.queue.front().current(broker.session));
  int retry = broker.tx.day;
  broker.queue.clear();
  clockMs += 1500;
  broker.poll(bus);
  assert(broker.tx.day == retry + 1);
  Message old = broker.queue.front();
  assert(old.current(broker.session) && !old.current(broker.session + 1));

  broker.online = false;
  broker.queue.clear();
  for (int i = 0; i < 86400; ++i) {
    clockMs += 1000;
    fresh(bus);
    broker.poll(bus);
  }
  assert(broker.queue.empty() && bus.veOK());
  broker.online = true;
  ++broker.session;
  broker.poll(bus);
  broker.receive("victron/live");
  broker.receive("bms/live");
  broker.receive("energy");
  broker.receive("diagnostics");
  broker.receive("victron/total");
  assert(broker.queue.empty()); // History anchor too old.

  clockMs += cycle;
  assert(!bus.bmsOK() && !bus.fresh(0) && !bus.currentHistory());
  ++broker.session;
  broker.poll(bus);
  broker.receive("victron/live", false);
  broker.receive("bms/live", false);
  broker.receive("energy");
  broker.receive("diagnostics");
  assert(broker.queue.empty());
  DynamicJsonDocument d(4096);
  bus.jbd.report(d.to<JsonObject>());
  assert(d["age_ms"].as<uint64_t>() == cycle);
  bus.lastBasic = clockMs;
  bus.battery(d.to<JsonObject>());
  assert(d["cells_mv"].size() == 0); // No resurrection of old cell data.

  fresh(bus);
  bus.historyAt = clockMs;
  bus.historyEpoch++;
  broker.poll(bus);
  broker.receive("victron/history/00");
  clockMs += 1500;
  broker.poll(bus, false);
  broker.receive("victron/live");
  broker.receive("victron/history/01");
  assert(broker.queue.empty());
  bus.historyEpoch++;
  clockMs += 1500;
  broker.poll(bus, false);
  broker.receive("victron/live");
  broker.receive("victron/history/00");

  // Exercise all 31 days, including periods with no records available.
  bus.days[1].valid = false;
  clockMs += 65000;
  fresh(bus);
  broker.poll(bus, false);
  broker.receive("victron/live");
  broker.receive("diagnostics");
  broker.receive("victron/total");
  for (int day = 2; day <= 30; ++day) {
    if (day != 2) {
      clockMs += 1500;
      fresh(bus);
      broker.poll(bus, false);
      broker.receive("victron/live");
    }
    if (day == 22) {
      broker.receive("diagnostics");
      broker.receive("victron/total");
    }
    char path[32];
    snprintf(path, sizeof path, "victron/history/%02d", day);
    broker.receive(path);
  }
  assert(broker.tx.day == 31);
  bus.historyAt = clockMs;
  clockMs += 1500;
  broker.poll(bus, false);
  broker.receive("victron/live");
  assert(broker.queue.empty());
  // One day at the maximum publish rate, with 60 seconds offline each hour.
  // Reconnect must always start with the current snapshot, with no backlog.
  Broker rolling;
  unsigned live = 0, sent = 0;
  for (int i = 0; i < 86400; ++i) {
    clockMs += 1000;
    fresh(bus);
    if (i % 30 == 0)
      bus.historyAt = clockMs;
    rolling.online = (i % 3600) >= 60;
    if (i % 3600 == 60)
      ++rolling.session;
    rolling.poll(bus);
    if (!rolling.online) {
      assert(rolling.queue.empty());
      continue;
    }
    rolling.receive("victron/live");
    rolling.receive("bms/live");
    rolling.receive("energy");
    ++live;
    sent += 3;
    while (!rolling.queue.empty()) {
      auto &msg = rolling.queue.front();
      assert(msg.current(rolling.session));
      ++sent;
      rolling.queue.pop_front();
    }
  }
  assert(!rolling.refused && live == 84960 && rolling.session == 25);
  std::cout << "24 simulated hours, 24 reconnects, " << sent
            << " messages consumed, no unforced drops.\n";
  Message invalid{};
  d.clear();
  d["huge"] = std::string(2800, 'x');
  assert(!d.overflowed() && !invalid.prepare("oversize", d, 1));
  DynamicJsonDocument tiny(4);
  tiny["missing"] = 1;
  assert(!invalid.prepare("overflow", tiny, 1));
  assert(sizeof(Message) <= 2624);
  std::cout << "MQTT simulation passed. Largest test payload " << broker.longest
            << " bytes, five queue entries " << 5 * sizeof(Message)
            << " bytes on host, " << broker.refused << " forced drops.\n";
}
