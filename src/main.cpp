#include "Acquisition.h"
#include "Config.h"
#include "Dashboard.h"
#include "Firmware.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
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
bool ap = false, maintenance = false;
uint32_t openedAt = 0;
DNSServer dns;
Firmware ota;
bool canUpload() {
  return ap && sunrail::openWindow(maintenance, millis(), openedAt) &&
         !ota.pending && !rebootAt;
}
bool setupClient() { return ap && http.client().localIP() == WiFi.softAPIP(); }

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
  o["maintenance"] = maintenance;
  o["ota_open"] = canUpload();
  o["pending"] = ota.pending;
  o["version"] = "0.2.0";
  o["slot"] = esp_ota_get_running_partition()->label;
  auto next = esp_ota_get_next_update_partition(nullptr);
  if (next)
    o["slot_bytes"] = next->size;
  static const size_t imageBytes = ESP.getSketchSize();
  o["image_bytes"] = imageBytes;
  o["min_heap"] = ESP.getMinFreeHeap();
  o["largest_block"] = ESP.getMaxAllocHeap();
  o["stack_free"] = uxTaskGetStackHighWaterMark(nullptr);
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
// A single synchronous HTTP client owns each multipart upload. Gate before
// touching flash, and recheck permissions before selecting the next slot.
void uploadPart() {
  auto &part = http.upload();
  if (part.status == UPLOAD_FILE_START) {
    if (!canUpload() || !setupClient() || http.header("X-Sunrail") != "1" ||
        !http.authenticate("admin", cfg.admin) || part.name != "firmware" ||
        !part.filename.endsWith(".sru")) {
      ota.abort("Maintenance AP, login and .sru required.");
      return;
    }
    ota.begin();
  } else if (part.status == UPLOAD_FILE_ABORTED)
    ota.abort("Upload cancelled.");
  else if (!canUpload())
    ota.abort("Window closed.");
  else if (part.status == UPLOAD_FILE_WRITE) {
    ota.write(part.buf, part.currentSize);
    bus.tick(cfg.bms);
  } else if (part.status == UPLOAD_FILE_END)
    ota.finish();
}
void endUpload() {
  if (!auth(true)) {
    ota.abort("Login required.");
    return;
  }
  if (!canUpload() || !setupClient()) {
    ota.abort("Update locked.");
    http.send(403, "text/plain", "Use the maintenance access point.");
    return;
  }
  if (!ota.commit()) {
    http.send(400, "text/plain", ota.error ? ota.error : "No valid image.");
    return;
  }
  http.send(200, "text/plain", "Verified. Restarting on the new slot.");
  rebootAt = millis();
}
void scan() {
  if (!auth(true))
    return;
  static bool running = false;
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) {
    http.send(202, "application/json", "{}");
    return;
  }
  if (!running) {
    WiFi.scanDelete();
    if (WiFi.scanNetworks(true, false, false, 140) == WIFI_SCAN_FAILED) {
      http.send(503, "text/plain", "Scan failed. Enter the SSID manually.");
      return;
    }
    running = true;
    http.send(202, "application/json", "{}");
    return;
  }
  running = false;
  DynamicJsonDocument d(4096);
  auto list = d.createNestedArray("networks");
  for (int i = 0; i < n && i < 24; i++) {
    auto row = list.createNestedObject();
    row["ssid"] = WiFi.SSID(i);
    row["rssi"] = WiFi.RSSI(i);
    row["open"] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
  }
  WiFi.scanDelete();
  respond(d);
}
void setupWeb() {
  const char *fields[] = {"X-Sunrail"};
  http.collectHeaders(fields, 1);
  http.on("/api/ota", HTTP_POST, endUpload, uploadPart);
  http.on("/api/scan", HTTP_POST, scan);
  http.on("/api/restart", HTTP_POST, [] {
    if (!auth(true))
      return;
    if (ota.pending) {
      http.send(409, "text/plain", "Waiting for boot confirmation.");
      return;
    }
    http.send(200, "text/plain", "Restarting.");
    rebootAt = millis();
  });
  http.onNotFound([] {
    if (setupClient()) {
      http.sendHeader("Location", "http://192.168.4.1/");
      http.send(302, "text/plain", "Open http://192.168.4.1/");
    } else
      http.send(404, "text/plain", "Unknown route");
  });
  http.on("/", HTTP_GET, [] {
    if (setupClient() && http.hostHeader() != "192.168.4.1" &&
        http.hostHeader() != "192.168.4.1:80") {
      http.sendHeader("Location", "http://192.168.4.1/");
      http.send(302, "text/plain", "Open setup");
      return;
    }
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
    if (ota.pending || rebootAt) {
      http.send(409, "text/plain", "Wait for boot confirmation.");
      return;
    }
    DynamicJsonDocument d(3072);
    Config next = cfg;
    if (http.arg("plain").length() > 2048 ||
        deserializeJson(d, http.arg("plain")) ||
        !next.read(d.as<JsonObject>())) {
      http.send(400, "text/plain",
                "Check pin assignments, lengths, topic, port and interval.");
      return;
    }
    // Never forward a saved password to a different network or broker.
    if ((strcmp(cfg.ssid, next.ssid) && *cfg.wifiKey &&
         !d["clearWifi"].as<bool>() && !strlen(d["wifiKey"] | "")) ||
        (strcmp(cfg.host, next.host) && *next.host && *cfg.secret &&
         !d["clearSecret"].as<bool>() && !strlen(d["secret"] | ""))) {
      http.send(400, "text/plain",
                "New destination. Re-enter its password or choose clear.");
      return;
    }
    if (!*next.host)
      next.secret[0] = 0;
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
  WiFi.mode(WIFI_AP_STA);
  ap = WiFi.softAP(node.c_str(), cfg.apKey);
  if (ap) {
    dns.setTTL(0);
    dns.start(53, "*", WiFi.softAPIP());
    Serial.printf("Setup network %s at http://192.168.4.1/\n", node.c_str());
  }
}
void button() {
  static uint32_t pressed = 0;
  static bool held = false;
  if (digitalRead(0)) {
    pressed = 0;
    held = false;
    return;
  }
  if (!pressed)
    pressed = millis();
  if (!held && millis() - pressed >= 3000 && !ota.pending) {
    held = true;
    maintenance = true;
    openedAt = millis();
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
    if (!ap)
      fallback();
    Serial.println("Maintenance AP open for 10 minutes. Release BOOT.");
  }
}
void network() {
  static uint32_t down = 0, attempt = 0;
  static bool up = false;
  button();
  if (ap)
    dns.processNextRequest();
  if (maintenance) {
    if (!sunrail::openWindow(true, millis(), openedAt) && digitalRead(0))
      ESP.restart();
    return;
  }
  if (WiFi.isConnected()) {
    if (!up) {
      if (ap) {
        dns.stop();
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
  pinMode(0, INPUT_PULLUP);
  ota.boot();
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
  ota.service((ap || WiFi.isConnected()) && ESP.getFreeHeap() > 30000 &&
              brokerState.load() != -9);
  if (rebootAt && millis() - rebootAt > 1200 && digitalRead(0))
    ESP.restart();
  delay(1);
}
