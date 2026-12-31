#include "Acquisition.h"
#include "CommandGate.h"
#include "Config.h"
#include "EnergyStore.h"
#include "Remote.h"
#ifndef SUNRAIL_VICTRON
#include "BoardIO.h"
#endif
#include "Modbus.h"
#include "Trust.h"
#include <driver/gpio.h>
#include <esp_timer.h>
#include <esp_arduino_version.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include <time.h>
#include "Telemetry.h"
#include "Discovery.h"
#include "Dashboard.h"
#include "Firmware.h"
#include "LanGrant.h"
#include <esp_random.h>
#include "Provisioning.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <PubSubClient.h>
#include <WebServer.h>
#include <WiFi.h>
#include <atomic>
#ifdef SUNRAIL_BLE
#include "BleSensors.h"
#endif
#ifdef SUNRAIL_ZB
#include "ZigbeeMeter.h"
#endif
#ifdef SUNRAIL_MATTER
#include "MatterMonitor.h"
#endif

#if defined(SUNRAIL_HELTEC) && !defined(SUNRAIL_WIRED)
#include "heltec/Bluetooth.h"
#include "heltec/Inputs.h"
heltec::Contacts inputs;
#endif
#ifdef SUNRAIL_MESH
#include "heltec/Mesh.h"
#endif
Acquisition bus;
Config cfg;
EnergyStore energyStore;
bool configReady = false, stationReady = false;
WebServer http(80);
String node;
uint32_t rebootAt = 0;
bool ap = false, maintenance = false;
uint32_t openedAt = 0;
DNSServer dns;
Firmware ota;
Relay relay;
#ifndef SUNRAIL_VICTRON
BoardIO hardware;
#endif
Modbus registers;
Trust trust;
std::atomic<bool> rtcUpdate{false},timeReady{false};
std::atomic<bool> synced{false};
Remote remote;
#ifndef SUNRAIL_VICTRON
esp_timer_handle_t releaseTimer = nullptr;
void setupRelay() {
  if (!cfg.relayMode || ota.pending) return;
  const auto pin = gpio_num_t(cfg.relayPin);
  // Preload the inactive level before enabling the output driver.
  gpio_config_t io{};
  io.pin_bit_mask = 1ULL << cfg.relayPin;
  io.mode = GPIO_MODE_OUTPUT;
  if (gpio_set_level(pin,cfg.relayLow) != ESP_OK || gpio_config(&io)!=ESP_OK) return;
  relay.drive = [](bool active) {
#ifdef SUNRAIL_WIRED
    active=active && !hardware.timeout.load();
#endif
    gpio_set_level(gpio_num_t(cfg.relayPin),active != cfg.relayLow);
  };
  if (cfg.relayMode==2) {
    esp_timer_create_args_t timer{};
    timer.callback = [](void*) { relay.release(); };
    timer.name = "relay-release";
    if (esp_timer_create(&timer,&releaseTimer)!=ESP_OK) return;
    relay.oneShot = [](unsigned ms) {
      return esp_timer_start_once(releaseTimer,1000ULL*ms)==ESP_OK;
    };
  }
  relay.ready = true;
}
#endif
void releaseAccessories() {
#ifndef SUNRAIL_VICTRON
  hardware.allOff();
#endif
}
bool rtcSeeded() {
#ifdef SUNRAIL_VICTRON
  return false;
#else
  return hardware.rtcSeed;
#endif
}
bool stationOnline() {
  return stationReady && !maintenance && !ap && WiFi.isConnected();
}
bool lanUpdateMode() {
#if !defined(SUNRAIL_HELTEC) || defined(SUNRAIL_WIRED)
  return stationOnline();
#else
  return false;
#endif
}
bool canUpload() {
#if defined(SUNRAIL_HELTEC) && !defined(SUNRAIL_WIRED)
  return false;
#endif
  if (relay.active.load() || relay.heat || relay.aux[0].on || relay.aux[1].on) return false;
  return !bus.writing() && (lanUpdateMode() || (ap && sunrail::openWindow(maintenance, millis(), openedAt))) &&
         !ota.pending && !rebootAt;
}
bool setupClient() { return ap && http.client().localIP() == WiFi.softAPIP(); }

CommandGate gate;
// Re-check the transport throughout an asynchronous write. The HTTP socket
// normally closes after the 202 response, before the UART readback arrives.
enum class WebRoute { Closed, Station, Recovery };
WebRoute writingOn = WebRoute::Closed;
bool webBusy() {
  return ota.pending || ota.receiving || ota.ready || rebootAt;
}
WebRoute commandRoute() {
#if defined(SUNRAIL_HELTEC) && !defined(SUNRAIL_WIRED)
  return WebRoute::Closed;
#else
  if (!webBusy()) {
    if (stationOnline()) return WebRoute::Station;
    if (ap && sunrail::openWindow(maintenance, millis(), openedAt))
      return WebRoute::Recovery;
  }
  return WebRoute::Closed;
#endif
}
bool webWriteActive() {
  return writingOn != WebRoute::Closed && commandRoute() == writingOn;
}
QueueHandle_t queueOut = nullptr, queueIn = nullptr, replies = nullptr;
std::atomic<bool> connected{false};
std::atomic<uint32_t> bridgeAt{0};
std::atomic<int> brokerState{-1};
std::atomic<unsigned> drops{0}, published{0}, sessions{0};

// Only this task touches the TCP client. DNS and broker timeouts must never
// delay the acquisition loop. Config changes take effect only on reboot.
void publisher(void *) {
  WiFiClient plain;
  WiFiClientSecure secure;
  if(cfg.plant.tls)secure.setCACert(trust.pem);
  Client &tcp=cfg.plant.tls ? static_cast<Client&>(secure) : static_cast<Client&>(plain);
  PubSubClient client(tcp);
  client.setServer(cfg.host, cfg.port);
  client.setSocketTimeout(3);
  if (!client.setBufferSize(3072)) {
    brokerState = -9;
    vTaskDelete(nullptr);
    return;
  }
  String root = String(cfg.topic) + "/", lwt = root + "availability";
  const String requestTopic = root + "command";
  const String bridgeTopic=root+"companion/opcua";
  if (cfg.remote||cfg.opcMonitor) client.setCallback([&requestTopic,&bridgeTopic](char *topic,uint8_t *data,unsigned len) {
    if(cfg.opcMonitor && bridgeTopic==topic){
      bridgeAt=(len==5&&!memcmp(data,"ready",5))?millis():0;
      return;
    }
    if (!cfg.remote || requestTopic!=topic || !len || len>240 || memchr(data,0,len)) return;
    Incoming in{};
    in.session = sessions.load();
    in.received = uptimeMs();
    memcpy(in.data,data,len);
    if (!xQueueSend(queueIn,&in,0)) drops++;
  });
  static Message m;
  size_t notice=integrations::count;
  uint32_t announced=0;
  for (;;) {
    if (!WiFi.isConnected() || !client.connected()) {
      connected = false;
      tcp.stop();
      if (!WiFi.isConnected() || (cfg.plant.tls && (!*trust.pem || !timeReady.load()))) {
        if(cfg.plant.tls)brokerState=-10;
        delay(1000);
        continue;
      }
      bridgeAt=0;
      xQueueReset(queueOut);
      if (cfg.remote) { xQueueReset(queueIn); xQueueReset(replies); }
      bool ok = client.connect(node.c_str(), *cfg.user ? cfg.user : nullptr,
                               *cfg.user ? cfg.secret : nullptr, lwt.c_str(), 1,
                               true, "offline");
      brokerState = client.state();
      if (!ok || (cfg.remote && !client.subscribe(requestTopic.c_str(),0)) ||
          !client.publish(lwt.c_str(), "online", true)) {
        tcp.stop();
        delay(5000);
        continue;
      }
      if(cfg.opcMonitor)client.subscribe(bridgeTopic.c_str(),0);
      if(cfg.haDiscovery || cfg.haRetire)notice=0;
      sessions++;
      connected = true;
    }
    if (!client.loop()) {
      brokerState = client.state();
      connected = false;
      continue;
    }
    if (notice<integrations::count && uint32_t(millis()-announced)>=75) {
      announced=millis();
      if(integrations::announce(cfg,node.c_str(),notice,[&](const char *topic,const char *body){
        return client.publish(topic,body,true);
      }))++notice;
      else {++drops; tcp.stop();continue;}
    }
    if ((cfg.remote && xQueueReceive(replies,&m,0)) ||
        xQueueReceive(queueOut, &m, pdMS_TO_TICKS(25))) {
      if (!m.current(sessions.load()) ||
          !client.publish((root + m.suffix).c_str(), m.data, false))
        drops++;
      else
        published++;
    }
  }
}
bool mqttWindow() {
  return cfg.remote && *cfg.host && connected.load() && WiFi.isConnected() &&
         !ap && !maintenance && !ota.pending && !ota.receiving && !ota.ready && !rebootAt;
}
void commandTick() {
  if (remote.pending && (!mqttWindow() || remote.session!=sessions.load())) {
    bus.control.valid(uptimeMs(),false);
    bus.fet.valid(uptimeMs(),false);
  }
  if (!mqttWindow()) { remote.reset(); return; }
  const unsigned session = sessions.load();
  Incoming in{};
  bool received = xQueueReceive(queueIn,&in,0);
  remote.run(session,received ? &in : nullptr,cfg,bus,relay,
    [session](const char *topic, JsonDocument &doc) {
      static Message m;
      if (m.prepare(topic,doc,session) && xQueueSend(replies,&m,0)) return true;
      drops++;
      return false;
    });
}
void diag(JsonObject o) {
  o["tls"]=bool(cfg.plant.tls);
  o["ca_set"]=bool(*trust.pem);
  o["clock_source"]=synced.load()?"ntp":rtcSeeded()?"rtc":"waiting";
  o["remote"] = cfg.remote;
  o["refused"] = remote.refused;
  relay.report(cfg,o.createNestedObject("relay"));
  o["node"] = node;
  o["name"] = cfg.name;
  o["ip"] = WiFi.isConnected() ? WiFi.localIP().toString()
                               : WiFi.softAPIP().toString();
  o["wifi"] = WiFi.isConnected();
  o["ipMode"] = cfg.lan.fixed() ? "static" : "dhcp";
  o["ipError"] = *cfg.ssid && !stationReady;
  if (WiFi.isConnected()) {
    o["mask"] = WiFi.subnetMask().toString();
    o["gateway"] = WiFi.gatewayIP().toString();
    o["dns"] = WiFi.dnsIP(0).toString();
    o["dns2"] = WiFi.dnsIP(1).toString();
  }
  o["ap"] = ap;
  o["maintenance"] = maintenance;
  o["ota_open"] = canUpload();
  o["ota_lan"] = lanUpdateMode();
  o["pending"] = ota.pending;
  o["version"] = sunrail::Version;
  o["profile"] = sunrail::Profile;
#ifdef SUNRAIL_MATTER
  o["radio_build"]="matter";
#elif defined(SUNRAIL_ZB)
  o["radio_build"]="zigbee";
#else
  o["radio_build"]="standard";
#endif
#ifdef SUNRAIL_C6
  o["veDuplex"]=cfg.veDuplex;
  o["vrx"]=cfg.vrx;
  o["vtx"]=cfg.vtx;
#endif
  o["ota_target"] = sunrail::Target;
#ifdef SUNRAIL_HELTEC
  o["heltec"]=true;
#ifdef SUNRAIL_WIRED
  o["wired"]=true;
#else
  o["ble_state"]=heltec::status();
  if(cfg.inputs)inputs.report(o.createNestedObject("inputs"),uptimeMs());
#endif
#ifdef SUNRAIL_MESH
  o["mesh"]=air::status();
  o["mesh_sent"]=air::accepted.load();
  o["mesh_skipped"]=air::skipped.load();
  if(air::accepted.load())o["mesh_age_s"]=uint32_t(millis()-air::lastSent.load())/1000;
  o["mesh_refused"]=air::refused.load();
#endif
#endif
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
  o["modbus"]=registers.started;
  o["mb_peer"]=registers.linked;
  o["mb_requests"]=registers.requests;
  o["mb_rejected"]=registers.rejected;
  const uint32_t stamp=bridgeAt.load();
  o["opc_heartbeat"]=cfg.opcMonitor && connected.load() && stamp && uint32_t(millis()-stamp)<35000;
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
  o["last_reject_flag"] = bus.lastRejectFlag;
  o["pid"] = bus.product;
  o["fw"] = bus.firmware & 0x3fff;
  if (bus.historyAt)
    o["history_age_s"] = (uptimeMs() - bus.historyAt) / 1000;
}
void publishTick() {
  static Telemetry telemetry;
  if (!connected.load())
    return;
  const unsigned session = sessions.load();
  auto emit = [session](const char *suffix, JsonDocument &d) {
                   static Message m;
                   if (m.prepare(suffix, d, session) && xQueueSend(queueOut, &m, 0))
                     return true;
                   drops++;
                   return false;
                 };
  telemetry.tick(bus,session,cfg.period,cfg.bms,diag,emit);
#ifdef SUNRAIL_BLE
  static uint64_t due=0;
  static unsigned seen=0;
  static bool second=false;
  if(seen!=session){due=uptimeMs()+400;second=false;seen=session;}
  if((cfg.jbdBle||cfg.vicBle) && uptimeMs()>=due){
    DynamicJsonDocument d(2304);
    if(cfg.jbdBle&&!second){
      blemon::jbd(d.to<JsonObject>());
      emit("jbd_ble/live",d);
      second=cfg.vicBle;
    }else{
      blemon::mppt.report(d.to<JsonObject>(),uptimeMs());
      emit("victron_ble/live",d);
      second=false;
    }
    due=uptimeMs()+(second?150:cfg.period*1000-(cfg.jbdBle&&cfg.vicBle?150:0));
  }
#endif
#if defined(SUNRAIL_HELTEC) && !defined(SUNRAIL_WIRED)
  if(cfg.inputs){
    static unsigned reported=0;
    static uint64_t sentAt=0;
    static int previous=-2;
    const auto now=uptimeMs();
    int mask=inputs.valid(now)?inputs.settled:-1;
    if((reported!=session || now-sentAt>=uint64_t(cfg.period)*1000 ||
        (now-sentAt>=250 && mask!=previous)) && uxQueueSpacesAvailable(queueOut)>0){
      StaticJsonDocument<512> report;
      inputs.report(report.to<JsonObject>(),now);
      static Message io;
      if(io.prepare("inputs",report,session) && xQueueSend(queueOut,&io,0)){
        sentAt=now;previous=mask;reported=session;
      }
    }
  }
#endif
  static unsigned prior=0;
  static uint64_t at=0;
  static uint32_t seq=0;
  uint64_t t=uptimeMs();
  if((session!=prior || seq!=relay.sequence || t-at>=uint64_t(cfg.period)*1000) &&
     uxQueueSpacesAvailable(queueOut)>0){
    static Message packet;
    DynamicJsonDocument d(2048);
    relay.reportPlant(d.to<JsonObject>(),cfg,bus);
#ifndef SUNRAIL_VICTRON
    d["inverter_request"]=relay.active.load();
#endif
    if(packet.prepare("plant",d,session) && xQueueSend(queueOut,&packet,0)){
      seq=relay.sequence;prior=session;at=t;
    }
  }

}
// A native API client may omit Origin. A browser-supplied Origin must match
// this device. LAN OTA keeps its stricter mandatory Origin check.
bool stationClient(bool requireOrigin) {
  if (!stationOnline()) return false;
  IPAddress addr=WiFi.localIP();
  if (http.client().localIP()!=addr ||
      !sunrail::LanGrant::neighbor(uint32_t(addr),uint32_t(http.client().remoteIP()),
                                   uint32_t(WiFi.subnetMask()))) return false;
  auto host=http.hostHeader();
  host.toLowerCase();
  if (host.endsWith(":80")) host.remove(host.length()-3);
  if (host!=addr.toString() && host!=node+".local" && host!=node) return false;
  String origin=http.header("Origin");
  return (!requireOrigin && !origin.length()) || origin==String("http://")+host;
}
bool localOrigin() { return lanUpdateMode() && stationClient(true); }
// Called only after auth() has checked login, interface and request headers.
bool commandClient() {
  const auto route=commandRoute();
  return route==WebRoute::Station || (route==WebRoute::Recovery && setupClient());
}
bool auth(bool post = false) {
  http.sendHeader("Cache-Control", "no-store");
  http.sendHeader("X-Frame-Options", "DENY");
  http.sendHeader("X-Content-Type-Options", "nosniff");
  if (!setupClient() && !stationClient(false)) {
    http.send(403, "text/plain", "Use the device address on the same local subnet.");
    return false;
  }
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
sunrail::LanGrant grant;
bool lanUpload=false;
void prepareUpload(){
  if(!auth(true))return;
  if(!canUpload() || !localOrigin() || ota.receiving || ota.ready) {
    http.send(403,"text/plain","Use the device IP on the same subnet after boot confirmation.");
    return;
  }
  StaticJsonDocument<384> req;
  if(http.header("Content-Type")!="application/json" || http.arg("plain").length()>200 ||
     deserializeJson(req,http.arg("plain")) || !req["bytes"].is<uint32_t>() ||
     !req["digest"].is<const char*>()){
    http.send(400,"text/plain","Invalid update request.");return;
  }
  uint32_t n=req["bytes"];
  uint8_t nonce[16];
  esp_fill_random(nonce,sizeof nonce);
  if(n<65536+sunrail::HeaderSize || n>sunrail::SlotSize+sunrail::HeaderSize ||
     !grant.issue(uint32_t(http.client().remoteIP()),n,req["digest"].as<const char*>(),nonce,uptimeMs())){
    http.send(400,"text/plain","Invalid package size or digest.");return;
  }
  http.send(200,"text/plain",grant.key);
}
bool uploadRoute(){
  if(lanUpload) return lanUpdateMode() && localOrigin() &&
      uint32_t(http.client().remoteIP())==grant.peer;
  return maintenance && setupClient();
}
// Use the raw reader with a bounded read wait. WebServer's multipart reader
// can block on a stalled client without returning control to loop().
void uploadPart(HTTPRaw &part) {
  if (http.header("Content-Type") != "application/octet-stream") {
    ota.abort("Use a binary Sunrail update.");
    return;
  }
  if (part.status == RAW_START) {
    lanUpload=false;
    if (!canUpload() || http.header("X-Sunrail") != "1" ||
        !http.authenticate("admin", cfg.admin)) {
      ota.abort("Update locked or login missing.");
      return;
    }
    if(lanUpdateMode()){
      if(!localOrigin() || !grant.take(uint32_t(http.client().remoteIP()),http.clientContentLength(),
                                       http.header("X-Sunrail-OTA").c_str(),uptimeMs())){
        ota.abort("Start a new update from the local dashboard.");return;
      }
      lanUpload=true;
    }
    if(!uploadRoute()){ota.abort("Wrong update interface.");return;}
    releaseAccessories();
    ota.begin(http.clientContentLength());
  } else if (part.status == RAW_ABORTED)
    ota.abort("Upload cancelled.");
  else if (!canUpload())
    ota.abort("Window closed.");
  else if (part.status == RAW_WRITE) {
    ota.write(part.buf, part.currentSize);
    if(lanUpload && ota.active && memcmp(grant.digest,ota.image.digest,32))
      ota.abort("Package differs from selected image.");
    bus.tick(cfg.bms);
  } else if (part.status == RAW_END)
    ota.finish();
}
void endUpload() {
  if (!auth(true)) {
    ota.abort("Login required.");
    return;
  }
  if (!canUpload() || !uploadRoute()) {
    ota.abort("Update locked.");
    http.send(403, "text/plain", "Update locked. Reopen Firmware & updates and try again.");
    return;
  }
  if (!ota.commit()) {
    http.send(400, "text/plain", ota.error ? ota.error : "No valid image.");
    return;
  }
  http.send(200, "text/plain", "Verified. Restarting on the new slot.");
  rebootAt = millis();
}
// Accept only the raw callback. WebServer also calls generic file handlers
// for multipart requests, whose upload buffers have a different type.
class UpdateHandler final : public RequestHandler {
public:
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  bool canHandle(WebServer &, HTTPMethod method, const String &url) override {
    return method == HTTP_POST && url == "/api/ota";
  }
  bool canRaw(WebServer &, const String &url) override { return url == "/api/ota"; }
  void raw(WebServer &, const String &, HTTPRaw &part) override { uploadPart(part); }
  bool handle(WebServer &, HTTPMethod, const String &) override {
#else
  bool canHandle(HTTPMethod method, String url) override {
    return method == HTTP_POST && url == "/api/ota";
  }
  bool canRaw(String url) override { return url == "/api/ota"; }
  void raw(WebServer &, String, HTTPRaw &part) override { uploadPart(part); }
  bool handle(WebServer &, HTTPMethod, String) override {
#endif
    endUpload();
    return true;
  }
};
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
#if defined(SUNRAIL_BLE) || defined(SUNRAIL_ZB) || defined(SUNRAIL_MATTER)
  http.on("/api/radio",HTTP_POST,[]{
    if(!auth(true))return;
    if(!commandClient()||bus.writing()||webBusy()){
      http.send(409,"text/plain","Wait for the gateway to be ready.");return;
    }
    StaticJsonDocument<160> d;
    if(http.arg("plain").length()>96||deserializeJson(d,http.arg("plain"))||d.size()!=1||!d["action"].is<const char*>()){
      http.send(400,"text/plain","Specify one radio action.");return;
    }
#ifdef SUNRAIL_BLE
    if(!cfg.radioMode && d["action"]=="scan"){
      blemon::discover(cfg);
      http.send(202,"text/plain","Scanning for ten seconds.");return;
    }
#endif
#ifdef SUNRAIL_ZB
    if(cfg.radioMode==integrations::ZigbeeEd){
      if(d["action"]=="join" && zbmeter::join()){
        http.send(202,"text/plain","Searching for an open Zigbee network.");return;
      }
      if(d["action"]=="forget" && (zbmeter::state==zbmeter::Joined||zbmeter::state==zbmeter::Rejoining)){
        if(!zbmeter::remembered(true,false)){http.send(500,"text/plain","Storage error.");return;}
        http.send(200,"text/plain","Restarting. Next join will replace Zigbee network credentials.");
        rebootAt=millis();return;
      }
    }
#endif
#ifdef SUNRAIL_MATTER
    if(cfg.radioMode>=integrations::MatterWifi && d["action"]=="code" && mattermon::pairable()){
      http.send(200,"text/plain",mattermon::pairingCode());return;
    }
#endif
    http.send(409,"text/plain","Action unavailable for this radio or current state.");
  });
#endif
  const char *fields[] = {"X-Sunrail", "Content-Type", "Origin", "X-Sunrail-OTA"};
  http.collectHeaders(fields, sizeof(fields)/sizeof(fields[0]));
  http.on("/api/ota/prepare", HTTP_POST, prepareUpload);
#if defined(SUNRAIL_HELTEC) && !defined(SUNRAIL_WIRED)
  http.on("/api/ble",HTTP_POST,[]{
    if(!auth(true))return;
    if(webBusy()) {http.send(409,"text/plain","Wait for startup or update completion.");return;}
    if(cfg.bms) {http.send(409,"text/plain","Disable polling and save before scanning.");return;}
    heltec::discover(http, http.arg("plain")=="{\"start\":true}");
  });
  for (const char *url : {"/api/ota","/api/output","/api/charger","/api/ca"})
    http.on(url, HTTP_POST,[]{http.send(403,"text/plain","Heltec monitor only.");});
#else
  http.addHandler(new UpdateHandler());
#endif
  http.on("/api/scan", HTTP_POST, scan);
  http.on("/api/events",HTTP_GET,[]{
    if(!auth())return;
    DynamicJsonDocument d(6144);
    relay.history(d.to<JsonArray>());
    respond(d);
  });
#ifndef SUNRAIL_VICTRON
  http.on("/api/journal",HTTP_GET,[]{
    if(!auth())return;
    DynamicJsonDocument d(6144);
    auto rows=d.createNestedArray("rows");
    d["head"]=hardware.journal.head;
    int offset=http.arg("offset").toInt();
    if(relay.framOK && offset>=0 && offset<1023)hardware.journal.page(rows,offset);
    respond(d);
  });
#endif
#if !defined(SUNRAIL_HELTEC) || defined(SUNRAIL_WIRED)
  http.on("/api/ca",HTTP_POST,[]{
    if(!auth(true))return;
    if(!commandClient() || bus.writing()){
      http.send(403,"text/plain","Install the CA on the LAN or recovery AP when idle.");return;
    }
    if(!trust.store(http.arg("plain"))){
      http.send(400,"text/plain","Expected one CA certificate in PEM, up to 3000 bytes.");return;
    }
    http.send(200,"text/plain","CA stored. Restarting with the existing settings.");
    rebootAt=millis();
  });
  http.on("/api/output", HTTP_POST, [] {
    if (!auth(true)) return;
    if (!commandClient()) {
      http.send(403,"text/plain","Controls require an idle gateway on the LAN or recovery AP.");
      return;
    }
    StaticJsonDocument<256> doc;
    String body = http.arg("plain");
    if (bus.writing() || http.header("Content-Type")!="application/json" || body.length()>100 ||
        deserializeJson(doc,body) || !doc.is<JsonObject>() || doc.size()!=2 ||
        !Remote::textField(doc["op"],24) || !doc["challenge"].is<uint32_t>() ||
        !gate.current() || doc["challenge"].as<uint32_t>()!=gate.challenge) {
      http.send(409,"text/plain","Wait for fresh authorization.");
      return;
    }
    const char *op=doc["op"];
    gate.challenge=0;
    Outcome r = dispatch(op,cfg,bus,relay,false);
    if (r==Outcome::Accepted) writingOn=commandRoute();
    if(r==Outcome::Accepted || r==Outcome::Output)relay.recordCommand(op,false);
    if(r==Outcome::PlantCommand)http.send(200,"text/plain","Request recorded. Check interlocks and live status.");
    else if (r==Outcome::Accepted) http.send(202,"text/plain","Checking device. Wait for readback.");
    else if (r==Outcome::Output) http.send(200,"text/plain","Relay commanded. Inverter state unknown.");
    else http.send(409,"text/plain","Check output settings, battery status and cooldown.");
  });
  http.on("/api/victron",HTTP_GET,[]{
    if(!auth())return;
    if(!commandClient()){http.send(403,"text/plain","Use the local LAN or recovery AP.");return;}
    DynamicJsonDocument d(8192);
    bus.editor.report(d.to<JsonObject>(),uptimeMs());
    respond(d);
  });
  http.on("/api/victron",HTTP_POST,[]{
    if(!auth(true))return;
    if(!commandClient()){http.send(403,"text/plain","Local administration is unavailable.");return;}
#ifdef SUNRAIL_C6
    if(bus.receiveOnly){http.send(409,"text/plain","Select RX & TX for charger settings.");return;}
#endif
    if(bus.writing()||!bus.veOK()||bus.product!=0xA056||bus.firmware!=0x4174){
      http.send(409,"text/plain","Wait for live SmartSolar 100/30 A056 firmware 1.74 and an idle bus.");return;
    }
    const String body=http.arg("plain");
    DynamicJsonDocument d(4096);
    if(http.header("Content-Type")!="application/json"||body.length()>1536||
       deserializeJson(d,body.c_str(),body.length())||!d.is<JsonObject>()){
      http.send(400,"text/plain","Send a JSON object.");return;
    }
    auto &e=bus.editor;
    auto now=uptimeMs();
    if(d.size()==1 && d["read"].is<bool>() && d["read"]==true){
      e.read(now,esp_random(),cfg.limitCap);
    }else{
      if(!gate.current()||!d["challenge"].is<uint32_t>()||d["challenge"]!=gate.challenge||
         !bus.editBatteryOK(cfg.bms)||(bus.control.started&&now-bus.control.started<5000)){
        http.send(409,"text/plain","Check the command challenge, cooldown and battery interlocks.");return;
      }
      gate.challenge=0;
      if(const char *why=e.save(d.as<JsonObjectConst>(),now,cfg.bms,bus.control.lastLimitWrite)){
        http.send(409,"text/plain",why);return;
      }
      bus.control.started=now;
      relay.recordCommand("victron.settings",false);
    }
    writingOn=commandRoute();
    char value[16];snprintf(value,sizeof value,"%lu",(unsigned long)e.snapshot);
    http.send(202,"text/plain",value);
  });
  http.on("/api/charger", HTTP_POST, [] {
    if (!auth(true)) return;
    if(bus.editor.busy()){http.send(409,"text/plain","Victron settings operation in progress.");return;}
    const String body = http.arg("plain");
    const int result = http.header("Content-Type") != "application/json" ? 400 :
        gate.submit(bus, commandClient() && !bus.fet.busy(), cfg.bms,
                    body.c_str(), body.length());
    if(result==202) writingOn=commandRoute();
    if(result==202)relay.recordCommand(bus.control.enable?"victron.enable":"victron.disable",false);
    const char *message = "Expected enable and challenge.";
    if (result == 403) message = "Controls require an idle gateway on the LAN or recovery AP.";
    if (result == 409) message = "Check live links, battery permission and command status. Wait for refresh.";
    if (result == 202) message = "Request accepted. Wait for charger readback.";
    http.send(result, "text/plain", message);
  });
#endif
  http.on("/api/restart", HTTP_POST, [] {
    if (!auth(true))
      return;
    if (webBusy() || bus.writing()) {
      http.send(409, "text/plain", "Waiting for boot confirmation or command completion.");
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
    DynamicJsonDocument d(14336);
#ifdef SUNRAIL_BLE
    if(cfg.jbdBle || cfg.vicBle || blemon::started)
      blemon::report(d.createNestedObject("wireless"));
#endif
#ifdef SUNRAIL_ZB
    if(cfg.radioMode==integrations::ZigbeeEd)zbmeter::report(d.createNestedObject("wireless"));
#endif
#ifdef SUNRAIL_MATTER
    if(cfg.radioMode>=integrations::MatterWifi)mattermon::report(d.createNestedObject("wireless"));
#endif
    relay.reportPlant(d.createNestedObject("plant"),cfg,bus);
    bus.totals(d.createNestedObject("energy"));
    bus.live(d.createNestedObject("v"));
    bus.battery(d.createNestedObject("b"));
    diag(d.createNestedObject("d"));
    auto c = d.createNestedObject("control");
    c["busy"] = bus.writing();
    c["status"] = bus.control.status;
    c["bms_status"] = bus.fet.status;
    c["bms_write"] = cfg.bmsWrite;
    c["battery_ok"] = bus.chargeAllowed(cfg.bms);
    c["local"] = commandClient();
    if (commandClient() && !bus.writing()
#ifdef SUNRAIL_C6
        && !bus.receiveOnly
#endif
        ) {
      auto token = gate.issue(bus.control, true, esp_random());
      if (token) c["challenge"] = token;
    }
    respond(d);
  });
  http.on("/api/registers", HTTP_GET, [] {
    if (!auth())
      return;
    DynamicJsonDocument d(14336);
    auto rows = d.to<JsonArray>();
    const bool counts = http.arg("counts")=="1";
    for (int j = 0; j < NR; j++) {
      auto a = rows.createNestedArray();
      a.add(bus.wireId(j));
      a.add(regs[j].key);
      if (bus.fresh(j))
        a.add(bus.samples[j].value);
      else
        a.add(nullptr);
      a.add(bus.registerFlag(j));
      if (bus.samples[j].at)
        a.add(uptimeMs() - bus.samples[j].at);
      else
        a.add(nullptr);
      if (counts) a.add(bus.rejectCount[j]);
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
    DynamicJsonDocument d(6144);
    cfg.write(d.to<JsonObject>());
    respond(d);
  });
  http.on("/api/config", HTTP_POST, [] {
    if (!auth(true))
      return;
    if (webBusy() || bus.writing()) {
      http.send(409, "text/plain", "Wait for boot confirmation or command completion.");
      return;
    }
    DynamicJsonDocument d(8192);
    Config next = cfg;
    const char *networkError=nullptr;
    if (http.arg("plain").length() > 3800 ||
        deserializeJson(d, http.arg("plain")) ||
        !next.read(d.as<JsonObject>(), &networkError)) {
      if (networkError) { http.send(400,"text/plain",networkError); return; }
      http.send(400, "text/plain",
#ifdef SUNRAIL_WIRED
                "Check fixed wiring, signed command settings and BMS/temperature interlocks.");
#elif defined(SUNRAIL_HELTEC)
                "Check Bluetooth address and type, Wi-Fi, broker and passwords.");
#else
                "Check GPIOs, NTP host, limits, Wi-Fi and schedule. Scheduling needs a maintained relay and BMS.");
#endif
      return;
    }
    if(next.plant.tls && !*trust.pem){
      http.send(400,"text/plain","Install a broker CA certificate first.");return;
    }
    if (next.outputsChanged(cfg) && !commandClient()) {
      http.send(403,"text/plain","Change control settings from the local LAN or recovery AP.");
      return;
    }
    // Never forward a saved password to a different network or broker.
    if (!next.destinationOK(cfg, d.as<JsonObject>())) {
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
    releaseAccessories();
    if (next.lan.fixed())
      http.send(200,"text/plain",String("Saved. After restart, open http://")+next.lan.ip+"/ on your LAN.");
    else http.send(200, "text/plain", "Saved. Rebooting. Check the DHCP lease or use the gateway .local name.");
    rebootAt = millis();
  });
  http.on("/api/rescan", HTTP_POST, [] {
    if (!auth(true))
      return;
#ifdef SUNRAIL_C6
    if(bus.receiveOnly){http.send(409,"text/plain","History requests require RX & TX.");return;}
#endif
    if(bus.writing()){http.send(409,"text/plain","Wait for command completion.");return;}
    bus.refresh(true);
    bus.identifyBms = cfg.bms;
    http.send(200, "text/plain",
              "Reading product, firmware and daily records.");
  });
  http.begin();
}
void fallback() {
  ap = WiFi.mode(WIFI_AP_STA) && WiFi.softAP(node.c_str(), cfg.apKey);
  if (!ap) {
    WiFi.mode(WIFI_STA);
    localConsole().println("AP start failed. Retrying.");
    return;
  }
  dns.setTTL(0);
  dns.start(53, "*", WiFi.softAPIP());
  localConsole().printf("Setup network %s at http://192.168.4.1/\n", node.c_str());
}
void button() {
  static uint32_t pressed = 0;
  static bool held = false;
  if (digitalRead(sunrail::BootPin)) {
    pressed = 0;
    held = false;
    return;
  }
  if (!pressed)
    pressed = millis();
  if (!held && millis() - pressed >= 3000 && !ota.pending) {
    held = true;
    maintenance = true;
    writingOn = WebRoute::Closed;
    openedAt = millis();
    gate.challenge = 0;
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
    localConsole().println("Maintenance enabled for 10 minutes. Release BOOT.");
  }
}
void restartGateway() {
  relay.release();releaseAccessories();
  if (cfg.bms && !ota.pending) energyStore.save(bus.energy, uptimeMs(), true);
  ESP.restart();
}
void startStation() {
  // Configuration failure must not silently fall back to a DHCP lease.
  stationReady = *cfg.ssid && cfg.lan.apply<IPAddress>(WiFi);
#ifdef SUNRAIL_MATTER
  if(cfg.radioMode==integrations::MatterWifi)WiFi.STA.enableIPv6();
#endif
  if (stationReady) WiFi.begin(cfg.ssid, cfg.wifiKey);
  else if (*cfg.ssid) localConsole().println("Failed to apply IPv4 settings. Opening setup AP.");
}
void network() {
  static sunrail::Provisioning wifi;
  button();
  if (ap)
    dns.processNextRequest();
  if (maintenance && !sunrail::openWindow(true, millis(), openedAt)) {
    if (!digitalRead(sunrail::BootPin)) return;
    // Preserve an explicitly armed schedule when the local console closes.
    if (cfg.schedule && !rebootAt && !ota.pending && !ota.receiving && !ota.ready) {
      maintenance = false;
      gate.challenge = 0;
      WiFi.setAutoReconnect(true);
      startStation();
    } else restartGateway();
    return;
  }
  const auto action = wifi.step(millis(), stationReady, WiFi.isConnected(), ap,
                                maintenance);
  if (action.lost) {
    gate.challenge = 0;
    writingOn = WebRoute::Closed;
    MDNS.end();
  }
  if (action.startAP)
    fallback();
  if (action.stopAP && WiFi.mode(WIFI_STA)) {
    dns.stop();
    ap = false;
  }
  if (action.joined) {

#if ESP_IDF_VERSION_MAJOR >= 6
    esp_sntp_set_time_sync_notification_cb(
#else
    sntp_set_time_sync_notification_cb(
#endif
    [](struct timeval *) { synced=true;rtcUpdate=true; });
    configTzTime(zones[cfg.timeZone], cfg.ntp);
    localConsole().printf("Dashboard http://%s or http://%s.local\n",
                  WiFi.localIP().toString().c_str(), node.c_str());
    if (MDNS.begin(node.c_str()))
      MDNS.addService("http", "tcp", 80);
  }
  if (action.reconnect)
    WiFi.reconnect();
}
void setup() {
#ifdef SUNRAIL_C6
  Serial0.begin(115200);
#endif
  Serial.begin(115200);
#ifdef SUNRAIL_C6
  // Give the HWCDC host time to enumerate before printing the first login.
  // Never wait indefinitely on a headless or USB-to-UART installation.
  for (int i=0; i<150 && !Serial; ++i) delay(10);
#else
  delay(900);
#endif
  pinMode(sunrail::BootPin, INPUT_PULLUP);
  ota.boot();
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  configReady = cfg.load(ota.pending);
  if (!configReady) {
    localConsole().println("Settings unavailable. UARTs and web disabled. Check NVS and restart.");
    WiFi.mode(WIFI_OFF);
    return;
  }
  setenv("TZ", zones[cfg.timeZone], 1);
  tzset();
  bus.energy.totals.zone = cfg.timeZone;
  bus.energy.totals.sunday = cfg.sunday;
  bus.energy.efficiency = cfg.inverterEfficiency;
  if (cfg.bms) energyStore.load(bus.energy);
  node = "sunrail-" + WiFi.macAddress().substring(9);
  node.replace(":", "");
  node.toLowerCase();
  localConsole().printf("%s | Type RESET-LOGIN + Enter to regenerate admin login.\n",
                node.c_str());
  localConsole().printf("Sunrail %s / %s\n", sunrail::Version, sunrail::Profile);
#ifdef SUNRAIL_C6
  bus.receiveOnly=!cfg.veDuplex;
  if(bus.receiveOnly) pinMode(cfg.vtx,INPUT);
  victronPort().setRxBufferSize(2048);
  victronPort().begin(19200, SERIAL_8N1, cfg.vrx, cfg.veDuplex ? cfg.vtx : -1);
  localConsole().printf("VE.Direct UART1 RX GPIO%d, TX %d (%s)\n",
      cfg.vrx,cfg.veDuplex ? cfg.vtx : -1,cfg.veDuplex?"HEX":"passive TEXT");
#else
  victronPort().begin(19200, SERIAL_8N1, cfg.vrx, cfg.vtx);
#endif
#if defined(SUNRAIL_HELTEC) && !defined(SUNRAIL_WIRED)
  heltec::start(cfg);
#elif !defined(SUNRAIL_VICTRON)
  if (cfg.bms)
    Serial1.begin(9600, SERIAL_8N1, cfg.brx, cfg.btx);
#endif
  if (*cfg.ssid) {
    WiFi.setHostname(node.c_str());
    startStation();
  }
  bus.identifyBms = cfg.bms;
  trust.load();
#ifndef SUNRAIL_VICTRON
  setupRelay();
#endif
  network();
  setupWeb();
  if (*cfg.host) {
    queueOut = xQueueCreate(5, sizeof(Message));
    if (cfg.remote) {
      queueIn = xQueueCreate(3,sizeof(Incoming));
      replies = xQueueCreate(3,sizeof(Message));
    }
    if (!queueOut || (cfg.remote && (!queueIn || !replies)) ||
        xTaskCreate(publisher, "mqtt", 10240, nullptr, 1, nullptr) != pdPASS)
      brokerState = -9;
  }
}
void loop() {
  if (!configReady) {
    ota.service(false);
    delay(1000);
    return;
  }
  static String input;
  static bool tooLong=false;
  auto &console=localConsole();
  while (console.available()) {
    char c = console.read();
    if (c == '\r' || c == '\n') {
      if (!tooLong && input == "RESET-LOGIN") {
        if (ota.pending || rebootAt || bus.writing())
          localConsole().println("Wait for boot confirmation or restart.");
        else if (!cfg.resetKey())
          localConsole().println("NVS error. Login reset failed.");
        else {
          delay(300);
          restartGateway();
        }
      }
      input = "";
      tooLong=false;
    } else if (input.length()<80 && c!=0)
      input += c;
    else tooLong=true;
  }
#ifndef SUNRAIL_VICTRON
  if (!ota.pending && cfg.relayMode && !relay.ready && !relay.drive) setupRelay();
  if(!hardware.initialized && !ota.pending)hardware.begin(cfg.plant,relay);
#endif
#if defined(SUNRAIL_HELTEC) && !defined(SUNRAIL_WIRED)
  heltec::receive(bus);
  if(cfg.inputs) {
    static bool ready=Wire1.begin(47,48,100000);
    static uint64_t next=0;
    const auto now=uptimeMs();
    if(ready && now>=next){
      Wire1.setTimeOut(10);
      heltec::pollContacts(Wire1,inputs,now);
      next=now+(inputs.at?20:1000);
    }
  }
#endif
#ifdef SUNRAIL_MESH
  static bool radioStarted=false;
  if(!radioStarted && hardware.initialized && !ota.pending){
    radioStarted=true;
    air::start(cfg);
  }
  air::publish(bus,webBusy()||maintenance||ap||bus.writing());
#endif
  bool chargerBusy=bus.control.busy(),fetBusy=bus.fet.busy();
  bool editing=bus.editor.busy();
  bus.tick(cfg.bms, remote.pending ? (mqttWindow() && remote.session==sessions.load()) : webWriteActive());
  if (!bus.writing()) writingOn=WebRoute::Closed;
  if(editing&&!bus.editor.busy()&&bus.editor.saving)relay.log(bus.editor.status,bus.editor.success);
  if(chargerBusy && !bus.control.busy())relay.log(bus.control.status,bus.control.verified);
  if(fetBusy && !bus.fet.busy())relay.log(bus.fet.status,bus.fet.verified);
  network();
  static uint32_t lastMeter = 0;
  if (millis() - lastMeter >= 100) {
    lastMeter = millis();
    timeval tv{};
    gettimeofday(&tv, nullptr);
#ifndef SUNRAIL_VICTRON
    bool paused=ota.pending || ota.receiving || ota.ready || rebootAt;
    if(hardware.initialized && !paused)hardware.read(cfg.plant,relay,bus,rtcUpdate.exchange(false));
    timeReady=synced.load() || hardware.rtcSeed;
    relay.sample(cfg,bus,paused,relay.active.load(),relay.resume);
    hardware.drive(relay,paused);
    if(!paused)hardware.journal.save(relay,bus);
    relay.tick(cfg, bus, tv.tv_sec, timeReady.load(),
               maintenance || ota.pending || ota.receiving || ota.ready || rebootAt);
#else
    timeReady=synced.load();
#endif
    bus.meterTick(uint64_t(tv.tv_sec) * 1000 + tv.tv_usec / 1000);
  }
  registers.run(stationOnline()&&!webBusy(),cfg,bus,relay);
  // Start optional stacks only after rollback confirmation and a usable LAN.
  if(!webBusy() && stationOnline() && !bus.writing()){
#ifdef SUNRAIL_BLE
    if(cfg.jbdBle||cfg.vicBle)blemon::start(cfg);
#endif
#ifdef SUNRAIL_ZB
    static bool checked=false;
    if(!checked && cfg.radioMode==integrations::ZigbeeEd){
      checked=true;
      if(zbmeter::remembered())zbmeter::join();
    }
#endif
  }
#ifdef SUNRAIL_MATTER
  // Thread can still report stale telemetry when the management station is offline.
  if(cfg.radioMode>=integrations::MatterWifi)
    mattermon::tick(cfg,bus,!webBusy() && stationOnline() && !bus.writing());
#endif
#ifdef SUNRAIL_ZB
  if(cfg.radioMode==integrations::ZigbeeEd)zbmeter::tick(bus);
#endif
#ifdef SUNRAIL_BLE
  blemon::receive();
#endif
  commandTick();
  publishTick();
  if (cfg.bms && !ota.pending && !ota.receiving && !ota.ready)
    energyStore.save(bus.energy, uptimeMs());
  http.handleClient();
  ota.service((ap || WiFi.isConnected()) && ESP.getFreeHeap() > 30000 &&
              brokerState.load() != -9);
  if (rebootAt && millis() - rebootAt > 1200 && digitalRead(sunrail::BootPin))
    restartGateway();
  delay(1);
}
