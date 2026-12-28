#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
struct Config {
  char name[33] = "Solar station", ssid[33] = "", wifiKey[64] = "",
       host[81] = "", user[65] = "", secret[97] = "", topic[81] = "solar",
       admin[65] = "", apKey[64] = "";
  int port = 1883, period = 5, vrx = 16, vtx = 17, brx = 26, btx = 27;
  bool bms = true;
  void write(JsonObject o, bool privateFields = false) const {
    o["name"] = name;
    o["ssid"] = ssid;
    o["host"] = host;
    o["user"] = user;
    o["topic"] = topic;
    o["port"] = port;
    o["period"] = period;
    o["vrx"] = vrx;
    o["vtx"] = vtx;
    o["brx"] = brx;
    o["btx"] = btx;
    o["bms"] = bms;
    if (privateFields) {
      o["apKey"] = apKey;
      o["admin"] = admin;
      o["secret"] = secret;
      o["wifiKey"] = wifiKey;
    }
  }
  template <size_t N>
  bool field(JsonObject o, const char *key, char (&out)[N],
             bool password = false) {
    if (!o.containsKey(key))
      return true;
    if (!o[key].is<const char *>())
      return false;
    const char *s = o[key];
    if (strlen(s) >= N)
      return false;
    for (auto p = s; *p; p++)
      if (uint8_t(*p) < 32)
        return false;
    if (*s || !password)
      strlcpy(out, s, N);
    return true;
  }
  bool read(JsonObject o) {
    if (!field(o, "name", name) || !field(o, "ssid", ssid) ||
        !field(o, "host", host) || !field(o, "user", user) ||
        !field(o, "topic", topic) || !field(o, "wifiKey", wifiKey, true) ||
        !field(o, "apKey", apKey, true) || !field(o, "admin", admin, true) ||
        !field(o, "secret", secret, true))
      return false;
    if (o["clearSecret"] == true)
      secret[0] = 0;
    if (o["clearWifi"] == true)
      wifiKey[0] = 0;
    if (!o["bms"].is<bool>())
      return false;
    port = o["port"] | 0;
    period = o["period"] | 0;
    vrx = o["vrx"] | -1;
    vtx = o["vtx"] | -1;
    brx = o["brx"] | -1;
    btx = o["btx"] | -1;
    bms = o["bms"] | false;
    int pins[] = {vrx, vtx, brx, btx};
    for (int i = 0; i < 4; i++) {
      bool safe = false;
      for (int x : {13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33})
        if (pins[i] == x)
          safe = true;
      if (!safe)
        return false;
      for (int j = 0; j < i; j++)
        if (pins[i] == pins[j])
          return false;
    }
    return *name && *topic && *topic != '/' &&
           topic[strlen(topic) - 1] != '/' && !strpbrk(topic, "+# ") &&
           !strpbrk(host, " /:") && port > 0 && port < 65536 && period >= 1 &&
           period <= 300 && strlen(admin) >= 12 &&
           (!*apKey || strlen(apKey) >= 12) &&
           (!*wifiKey || strlen(wifiKey) >= 8);
  }
  bool store() {
    Preferences pref;
    if (!pref.begin("sunrail", false))
      return false;
    DynamicJsonDocument doc(2304);
    write(doc.to<JsonObject>(), true);
    String json;
    serializeJson(doc, json);
    bool ok =
        !doc.overflowed() && pref.putString("config", json) == json.length();
    pref.end();
    return ok;
  }
  void newAccessKey() {
    snprintf(apKey, sizeof apKey, "%08lx%08lx", (unsigned long)esp_random(),
             (unsigned long)esp_random());
    Serial.printf("Save setup Wi-Fi key: %s\n", apKey);
  }
  void resetKey() {
    newAccessKey();
    snprintf(admin, sizeof admin, "%08lx%08lx", (unsigned long)esp_random(),
             (unsigned long)esp_random());
    if (store())
      Serial.printf("Save your new web login: admin / %s\n", admin);
    else
      Serial.println("NVS error. Check flash.");
  }
  void load() {
    Preferences pref;
    pref.begin("sunrail", false);
    String json = pref.getString("config", "");
    pref.end();
    DynamicJsonDocument doc(2304);
    if (deserializeJson(doc, json) || !read(doc.as<JsonObject>())) {
      *this = Config();
      resetKey();
    } else if (!*apKey) {
      newAccessKey();
      store();
    }
  }
};
