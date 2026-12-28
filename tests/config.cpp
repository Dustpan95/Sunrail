#include "Config.h"
#include <cassert>
#include <iostream>
int main() {
  Config c;
  c.load();
  assert(strlen(c.apKey) >= 12 && strlen(c.admin) >= 12);
  DynamicJsonDocument d(4096);
  c.write(d.to<JsonObject>());
  for (auto k : {"secret", "admin", "wifiKey", "apKey"})
    assert(!d.containsKey(k));
  // Round-trip the browser payload. ArduinoJson can borrow pointers from
  // Config::write, so reading the same document into c would alias its fields.
  String response;
  serializeJson(d, response);
  assert(!deserializeJson(d, response));
  auto ok = [&]() {
    Config t = c;
    return t.read(d.as<JsonObject>());
  };
  assert(ok());
  for (int x : {0, 1, 3, 6, 7, 8, 9, 10, 11, 12, 17, 26, 27, 34, 99}) {
    d["vrx"] = x;
    assert(!ok());
  }
  d["vrx"] = 32;
  d["port"] = 65536;
  assert(!ok());
  d["port"] = 1883;
  for (auto t : {"", "solar/#", "solar+", "/foo", "a/", "a b"}) {
    d["topic"] = t;
    assert(!ok());
  }
  d["topic"] = "shed/power";
  for (auto k : {"secret", "admin", "wifiKey", "apKey"})
    d[k] = "example-value-test";
  d["ssid"] = "my simulation";
  d["period"] = 1;
  d["bms"] = false;
  assert(c.read(d.as<JsonObject>()) && c.store());
  Config reboot;
  reboot.load();
  assert(!reboot.bms && reboot.vrx == 32 && reboot.period == 1 &&
         String(reboot.topic) == "shed/power");
  assert(String(reboot.admin) == "example-value-test" &&
         String(reboot.apKey) == reboot.admin);
  d["secret"] = "";
  d["wifiKey"] = "";
  assert(reboot.read(d.as<JsonObject>()) && *reboot.secret && *reboot.wifiKey);
  d["clearWifi"] = true;
  d["clearSecret"] = true;
  assert(reboot.read(d.as<JsonObject>()) && !*reboot.secret &&
         !*reboot.wifiKey);
  std::cout << "Configuration validation, password redaction and mock flash "
               "persistence passed.\n";
}
