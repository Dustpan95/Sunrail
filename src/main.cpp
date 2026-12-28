#include <Arduino.h>
#include "Acquisition.h"
#include "Config.h"
#include "Dashboard.h"
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <PubSubClient.h>
#include <WebServer.h>
#include <WiFi.h>
#include <atomic>

Acquisition bus;
Config cfg;
WebServer http(80);
String node;
uint32_t rebootAt = 0;
bool ap = false;
struct Message {
  char suffix[32], data[2560];
};
QueueHandle_t queueOut = nullptr;
std::atomic<bool> connected{false};
std::atomic<int> brokerState{-1};
std::atomic<unsigned> drops{0}, published{0}, sessions{0};

// Only this task touches the TCP client. DNS and broker timeouts must never
// delay the acquisition loop. Config changes take effect only on reboot.
void publisher(void *) {
  WiFiClient tcp;
  PubSubClient client(tcp);
  client.setServer(cfg.host, cfg.port);
  client.setSocketTimeout(3);
  if (!client.setBufferSize(3072)) {
    brokerState = -9;
    vTaskDelete(nullptr);
    return;
  }
  String root = String(cfg.topic) + "/", lwt = root + "availability";
  static Message m;
  for (;;) {
    if (!WiFi.isConnected() || !client.connected()) {
      connected = false;
      tcp.stop();
      if (!WiFi.isConnected()) {
        delay(1000);
        continue;
      }
      xQueueReset(queueOut);
      bool ok = client.connect(node.c_str(), *cfg.user ? cfg.user : nullptr,
                               *cfg.user ? cfg.secret : nullptr, lwt.c_str(), 1,
                               true, "offline");
      brokerState = client.state();
      if (!ok || !client.publish(lwt.c_str(), "online", true)) {
        tcp.stop();
        delay(5000);
        continue;
      }
      sessions++;
      connected = true;
    }
    if (!client.loop()) {
      brokerState = client.state();
      connected = false;
      continue;
    }
    if (xQueueReceive(queueOut, &m, pdMS_TO_TICKS(25))) {
      if (!client.publish((root + m.suffix).c_str(), m.data, false))
        drops++;
      else
        published++;
    }
  }
}
void emitJson(const char *suffix, JsonDocument &d) {
  static Message m;
  strlcpy(m.suffix, suffix, sizeof m.suffix);
  if (d.overflowed() || measureJson(d) >= sizeof m.data) {
    drops++;
    return;
  }
  serializeJson(d, m.data, sizeof m.data);
  if (!xQueueSend(queueOut, &m, 0))
    drops++;
}
void diag(JsonObject o) {
  o["node"] = node;
  o["name"] = cfg.name;
  o["ip"] = WiFi.isConnected() ? WiFi.localIP().toString()
                               : WiFi.softAPIP().toString();
  o["wifi"] = WiFi.isConnected();
  o["ap"] = ap;
  if (WiFi.isConnected())
    o["rssi"] = WiFi.RSSI();
  o["mqtt"] = connected.load();
  o["enabled"] = bool(*cfg.host);
  o["broker_code"] = brokerState.load();
  o["sent"] = published.load();
  o["drops"] = drops.load();
  o["uptime"] = esp_timer_get_time() / 1000000ULL;
  o["free"] = ESP.getFreeHeap();
  o["bms_enabled"] = cfg.bms;
  bus.ve.report(o.createNestedObject("ve"));
  bus.jbd.report(o.createNestedObject("jbd"));
  o["rejected"] = bus.rejected;
  o["last_reject"] = bus.lastReject;
  o["pid"] = bus.product;
  o["fw"] = bus.firmware & 0x3fff;
  if (bus.historyAt)
    o["history_age_s"] = (millis() - bus.historyAt) / 1000;
}
void publishTick() {
  static uint32_t last = 0, statusAt = 0, dayAt = 0, scanAt = 0;
  static unsigned seen = 0;
  static int day = 31;
  if (!connected.load())
    return;
  uint32_t t = millis();
  bool start = seen != sessions.load();
  if (start) {
    seen = sessions.load();
    day = 0;
    scanAt = t;
  }
  if (start || t - last >= uint32_t(cfg.period) * 1000) {
    last = t;
    DynamicJsonDocument d(4608);
    bus.live(d.to<JsonObject>());
    d["ms"] = t;
    emitJson("victron/live", d);
    if (cfg.bms) {
      bus.battery(d.to<JsonObject>());
      d["ms"] = t;
      emitJson("bms/live", d);
    }
  }
  if (start || t - statusAt >= 30000) {
    statusAt = t;
    DynamicJsonDocument d(4096);
    diag(d.to<JsonObject>());
    emitJson("diagnostics", d);
    if (bus.totalLen) {
      bus.summary(d.to<JsonObject>());
      emitJson("victron/total", d);
    }
  }
  if (t - scanAt > 900000) {
    day = 0;
    scanAt = t;
  }
  if (day < 31 && t - dayAt >= 1500 && bus.days[day].valid) {
    dayAt = t;
    DynamicJsonDocument d(1536);
    bus.day(d.to<JsonObject>(), day);
    char path[32];
    snprintf(path, sizeof path, "victron/history/%02d", day);
    emitJson(path, d);
    day++;
  } else if (day < 31 && t - scanAt > 65000 && !bus.days[day].valid)
    day++;
}
bool auth(bool post = false) {
  http.sendHeader("Cache-Control", "no-store");
  http.sendHeader("X-Frame-Options", "DENY");
  http.sendHeader("X-Content-Type-Options", "nosniff");
  if (!http.authenticate("admin", cfg.admin)) {
    http.requestAuthentication();
    return false;
  }
  if (post && http.header("X-Sunrail") != "1") {
    http.send(403, "text/plain", "Request refused");
    return false;
  }
  return true;
}
void respond(JsonDocument &d) {
  if (d.overflowed()) {
    http.send(503, "text/plain", "JSON buffer full");
    return;
  }
  String data;
  data.reserve(measureJson(d) + 1);
  serializeJson(d, data);
  http.send(200, "application/json", data);
}
void setupWeb() {
  const char *fields[] = {"X-Sunrail"};
  http.collectHeaders(fields, 1);
  http.on("/", HTTP_GET, [] {
    if (!auth())
      return;
    http.sendHeader("Content-Encoding", "gzip");
    http.send_P(200, "text/html; charset=utf-8", (PGM_P)page, sizeof page);
  });
  http.on("/api/live", HTTP_GET, [] {
    if (!auth())
      return;
    DynamicJsonDocument d(9216);
    bus.live(d.createNestedObject("v"));
    bus.battery(d.createNestedObject("b"));
    diag(d.createNestedObject("d"));
    respond(d);
  });
  http.on("/api/registers", HTTP_GET, [] {
    if (!auth())
      return;
    DynamicJsonDocument d(14336);
    auto rows = d.to<JsonArray>();
    for (int j = 0; j < NR; j++) {
      auto a = rows.createNestedArray();
      a.add(regs[j].id);
      a.add(regs[j].key);
      if (bus.fresh(j))
        a.add(bus.samples[j].value);
      else
        a.add(nullptr);
      a.add(bus.samples[j].flag);
      if (bus.samples[j].at)
        a.add(millis() - bus.samples[j].at);
      else
        a.add(nullptr);
    }
    respond(d);
  });
  http.on("/api/history", HTTP_GET, [] {
    if (!auth())
      return;
    DynamicJsonDocument d(24000);
    bus.summary(d.createNestedObject("total"));
    auto a = d.createNestedArray("days");
    for (int j = 0; j < 31; j++)
      if (bus.days[j].valid)
        bus.day(a.createNestedObject(), j);
    respond(d);
  });
  http.on("/api/config", HTTP_GET, [] {
    if (!auth())
      return;
    DynamicJsonDocument d(2048);
    cfg.write(d.to<JsonObject>());
    respond(d);
  });
  http.on("/api/config", HTTP_POST, [] {
    if (!auth(true))
      return;
    DynamicJsonDocument d(3072);
    Config next = cfg;
    if (http.arg("plain").length() > 2048 ||
        deserializeJson(d, http.arg("plain")) ||
        !next.read(d.as<JsonObject>())) {
      http.send(400, "text/plain",
                "Check pin assignments, lengths, topic, port and interval.");
      return;
    }
    if (!next.store()) {
      http.send(500, "text/plain", "Flash write failed");
      return;
    }
    http.send(200, "text/plain", "Saved. Rebooting. Check USB for the new IP.");
    rebootAt = millis();
  });
  http.on("/api/rescan", HTTP_POST, [] {
    if (!auth(true))
      return;
    bus.refresh();
    http.send(200, "text/plain",
              "Reading product, firmware and daily records.");
  });
  http.begin();
}
void fallback() {
  char key[20];
  snprintf(key, sizeof key, "%08lx%08lx", (unsigned long)esp_random(),
           (unsigned long)esp_random());
  WiFi.mode(WIFI_AP_STA);
  ap = WiFi.softAP(node.c_str(), key);
  if (ap)
    Serial.printf("Setup network %s / %s at http://192.168.4.1\n", node.c_str(),
                  key);
}
void network() {
  static uint32_t down = 0, attempt = 0;
  static bool up = false;
  if (WiFi.isConnected()) {
    if (!up) {
      if (ap) {
        WiFi.softAPdisconnect(true);
        ap = false;
      }
      Serial.printf("Dashboard http://%s or http://%s.local\n",
                    WiFi.localIP().toString().c_str(), node.c_str());
      if (MDNS.begin(node.c_str()))
        MDNS.addService("http", "tcp", 80);
      up = true;
    }
    down = millis();
  } else {
    if (up) {
      MDNS.end();
      up = false;
    }
    if (!ap && millis() - down > 45000)
      fallback();
    if (*cfg.ssid && millis() - attempt > 30000) {
      attempt = millis();
      WiFi.reconnect();
    }
  }
}
void setup() {
  Serial.begin(115200);
  delay(900);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  cfg.load();
  node = "sunrail-" + WiFi.macAddress().substring(9);
  node.replace(":", "");
  node.toLowerCase();
  Serial.printf("%s | Type RESET-LOGIN + Enter to regenerate admin login.\n",
                node.c_str());
  Serial2.begin(19200, SERIAL_8N1, cfg.vrx, cfg.vtx);
  if (cfg.bms)
    Serial1.begin(9600, SERIAL_8N1, cfg.brx, cfg.btx);
  if (*cfg.ssid) {
    WiFi.setHostname(node.c_str());
    WiFi.begin(cfg.ssid, cfg.wifiKey);
  } else
    fallback();
  setupWeb();
  if (*cfg.host) {
    queueOut = xQueueCreate(5, sizeof(Message));
    if (!queueOut ||
        xTaskCreate(publisher, "mqtt", 7168, nullptr, 1, nullptr) != pdPASS)
      brokerState = -9;
  }
}
void loop() {
  static String input;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (input == "RESET-LOGIN") {
        cfg.resetKey();
        delay(300);
        ESP.restart();
      }
      input = "";
    } else if (input.length() < 40)
      input += c;
  }
  bus.tick(cfg.bms);
  network();
  publishTick();
  http.handleClient();
  if (rebootAt && millis() - rebootAt > 1200)
    ESP.restart();
  delay(1);
}
