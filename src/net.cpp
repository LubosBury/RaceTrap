#include "net.h"

#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <Update.h>
#include <WiFi.h>

#include "improv_ble.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

namespace {
// Stop the camera (DMA, XCLK) before a software reset; an S3 sometimes hangs on
// reboot after OTA when the camera is still streaming.
void safeRestart() {
  stopCamera();
  WiFi.disconnect(false);
  delay(200);
  ESP.restart();
}

const char* AP_SSID = "RaceTrap";
const char* AP_PASS = "racetrap123";
const char* HOST = "racetrap";
const uint32_t CONNECT_TIMEOUT_MS = 15000;
const uint32_t LOST_TO_AP_MS = 60000;  // STA down this long -> open AP again

WebServer* web;
Preferences prefs;
WiFiClient tcp;
PubSubClient mqtt(tcp);

String ssid, pass;                 // stored home Wi-Fi
String mHost, mUser, mPass;        // MQTT broker
uint16_t mPort = 1883;
String devId;                      // last 3 MAC bytes, e.g. "43628c"
String base;                       // racetrap/<devId>
bool apOn = false;
uint32_t staLostAt = 0, mqttRetryAt = 0, lastPubCheck = 0;
uint32_t pubCrossings = UINT32_MAX;
int mqttRc = 0;  // last PubSubClient state, shown in the UI
String pubState;

String jsonEsc(const String& s) {
  String o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if ((uint8_t)c >= 0x20) o += c;
  }
  return o;
}

void loadPrefs() {
  prefs.begin("net", true);
  ssid = prefs.getString("ssid", "");
  pass = prefs.getString("pass", "");
  mHost = prefs.getString("mhost", "");
  mPort = prefs.getUShort("mport", 1883);
  mUser = prefs.getString("muser", "");
  mPass = prefs.getString("mpass", "");
  prefs.end();
#ifdef WIFI_SSID
  if (ssid.isEmpty()) { ssid = WIFI_SSID; pass = WIFI_PASS; }
#endif
}

void startAp() {
  if (apOn) return;
  WiFi.mode(ssid.isEmpty() ? WIFI_AP : WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASS);
  apOn = true;
  Serial.printf("AP '%s' / %s, UI: http://%s\n", AP_SSID, AP_PASS, WiFi.softAPIP().toString().c_str());
}

void stopAp() {
  if (!apOn) return;
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apOn = false;
  Serial.println("AP off");
}

bool connectSta(const String& s, const String& p) {
  Serial.printf("Wi-Fi: connecting to '%s'", s.c_str());
  WiFi.mode(apOn ? WIFI_AP_STA : WIFI_STA);
  WiFi.begin(s.c_str(), p.c_str());
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < CONNECT_TIMEOUT_MS) {
    delay(250);
    Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Wi-Fi: failed");
    return false;
  }
  Serial.printf("Wi-Fi: connected, UI: http://%s  (http://%s.local)\n", WiFi.localIP().toString().c_str(), HOST);
  return true;
}

void saveWifi(const String& s, const String& p) {
  prefs.begin("net", false);
  prefs.putString("ssid", s);
  prefs.putString("pass", p);
  prefs.end();
  ssid = s;
  pass = p;
}

// ---------- MQTT / Home Assistant discovery ----------
String deviceJson() {
  return String("{\"ids\":[\"racetrap_") + devId + "\"],\"name\":\"RaceTrap\",\"mf\":\"RaceTrap\",\"mdl\":\"ESP32 camera lap timer\",\"sw\":\"" FW_VERSION
         "\",\"cu\":\"http://" + WiFi.localIP().toString() + "/\"}";
}

void pubDiscovery(const char* comp, const char* key, const String& extra) {
  String topic = String("homeassistant/") + comp + "/racetrap_" + devId + "/" + key + "/config";
  String p = String("{\"uniq_id\":\"racetrap_") + devId + "_" + key + "\",\"obj_id\":\"racetrap_" + key +
             "\",\"avty_t\":\"" + base + "/status\",\"dev\":" + deviceJson() + "," + extra + "}";
  mqtt.publish(topic.c_str(), p.c_str(), true);
}

void announce() {
  const String st = "\"stat_t\":\"" + base + "/state\"";
  pubDiscovery("sensor", "status", "\"name\":\"Stav\"," + st + ",\"val_tpl\":\"{{ value_json.state }}\",\"ic\":\"mdi:flag-checkered\"");
  pubDiscovery("sensor", "last_lap", "\"name\":\"Poslední kolo\"," + st +
               ",\"val_tpl\":\"{{ value_json.last }}\",\"unit_of_meas\":\"s\",\"dev_cla\":\"duration\",\"sug_dsp_prc\":3");
  pubDiscovery("sensor", "best_lap", "\"name\":\"Nejlepší kolo\"," + st +
               ",\"val_tpl\":\"{{ value_json.best }}\",\"unit_of_meas\":\"s\",\"dev_cla\":\"duration\",\"sug_dsp_prc\":3");
  pubDiscovery("sensor", "total", "\"name\":\"Celkový čas\"," + st +
               ",\"val_tpl\":\"{{ value_json.total }}\",\"unit_of_meas\":\"s\",\"dev_cla\":\"duration\",\"sug_dsp_prc\":3");
  pubDiscovery("sensor", "laps", "\"name\":\"Počet kol\"," + st + ",\"val_tpl\":\"{{ value_json.laps }}\",\"ic\":\"mdi:counter\"");
  pubDiscovery("sensor", "racer", "\"name\":\"Závodník\"," + st + ",\"val_tpl\":\"{{ value_json.racer }}\",\"ic\":\"mdi:account\"");
  pubDiscovery("sensor", "leader", "\"name\":\"Vede\"," + st + ",\"val_tpl\":\"{{ value_json.leader }}\",\"ic\":\"mdi:trophy\"");
  pubDiscovery("button", "reset", "\"name\":\"Nový závod\",\"cmd_t\":\"" + base + "/cmd\",\"pl_prs\":\"reset\",\"ic\":\"mdi:restart\"");
}

void onMqtt(char* topic, byte* payload, unsigned int len) {
  String p;
  for (unsigned i = 0; i < len; i++) p += (char)payload[i];
  if (String(topic) == base + "/cmd" && p == "reset") resetRace();
}

void publishState(const RaceSnapshot& r) {
  uint32_t best = 0, total = 0;
  for (uint32_t l : r.laps) {
    total += l;
    if (!best || l < best) best = l;
  }
  const uint32_t last = r.laps.empty() ? 0 : r.laps.back();
  auto sec = [](uint32_t ms) { return ms ? String(ms / 1000.0, 3) : String("null"); };
  String j = String("{\"state\":\"") + r.state + "\",\"laps\":" + r.laps.size() + ",\"last\":" + sec(last) +
             ",\"best\":" + sec(best) + ",\"total\":" + sec(r.state[0] == 'a' ? 0 : r.elapsedMs) + ",\"racer\":\"" + jsonEsc(r.racer) +
             "\",\"leader\":\"" + jsonEsc(r.leader) + "\"}";
  mqtt.publish((base + "/state").c_str(), j.c_str(), true);
}

void mqttLoop() {
  if (mHost.isEmpty() || WiFi.status() != WL_CONNECTED) return;
  if (!mqtt.connected()) {
    if (millis() < mqttRetryAt) return;
    mqttRetryAt = millis() + 5000;
    mqtt.setServer(mHost.c_str(), mPort);
    const String cid = "racetrap-" + devId;
    if (!mqtt.connect(cid.c_str(), mUser.isEmpty() ? nullptr : mUser.c_str(), mPass.isEmpty() ? nullptr : mPass.c_str(),
                      (base + "/status").c_str(), 0, true, "offline")) {
      mqttRc = mqtt.state();
      Serial.printf("MQTT: connect to %s:%u failed (%d)\n", mHost.c_str(), mPort, mqttRc);
      return;
    }
    Serial.println("MQTT: connected");
    mqttRc = 0;
    mqtt.publish((base + "/status").c_str(), "online", true);
    mqtt.subscribe((base + "/cmd").c_str());
    announce();
    pubCrossings = UINT32_MAX;  // force state publish
  }
  mqtt.loop();
  if (millis() - lastPubCheck < 100) return;
  lastPubCheck = millis();
  RaceSnapshot r = getRaceSnapshot();
  if (r.crossings != pubCrossings || pubState != r.state) {
    publishState(r);
    pubCrossings = r.crossings;
    pubState = r.state;
  }
}

// ---------- web endpoints ----------
void handleWifi() {
  const String s = web->arg("ssid");
  if (s.isEmpty()) return web->send(400, "text/plain", "ssid missing");
  saveWifi(s, web->arg("pass"));
  web->send(200, "text/plain", "ok, restarting");
  delay(500);
  safeRestart();
}

void handleMqtt() {
  prefs.begin("net", false);
  prefs.putString("mhost", web->arg("host"));
  const long port = web->arg("port").toInt();
  prefs.putUShort("mport", port > 0 && port < 65536 ? port : 1883);
  prefs.putString("muser", web->arg("user"));
  if (web->hasArg("pass")) prefs.putString("mpass", web->arg("pass"));  // empty field keeps the old one
  prefs.end();
  loadPrefs();
  mqtt.disconnect();
  mqttRetryAt = 0;
  web->send(204);
}

void handleUpdateDone() {
  const bool ok = !Update.hasError();
  web->send(ok ? 200 : 500, "text/plain", ok ? "OK, restartuju…" : Update.errorString());
  delay(500);
  if (ok) safeRestart();
}

void handleUpload() {
  HTTPUpload& u = web->upload();
  if (u.status == UPLOAD_FILE_START) {
    Serial.printf("OTA (web): %s\n", u.filename.c_str());
    Update.begin(UPDATE_SIZE_UNKNOWN);
  } else if (u.status == UPLOAD_FILE_WRITE) {
    Update.write(u.buf, u.currentSize);
  } else if (u.status == UPLOAD_FILE_END) {
    Update.end(true);
  }
}
}  // namespace

String netStatusJson() {
  String j = "{\"fw\":\"" FW_VERSION "\",\"ssid\":\"" + jsonEsc(ssid) + "\",\"sta\":" + (WiFi.status() == WL_CONNECTED ? "true" : "false");
  j += ",\"ip\":\"" + WiFi.localIP().toString() + "\",\"rssi\":" + String(WiFi.RSSI());
  j += ",\"ap\":" + String(apOn ? "true" : "false");
  j += ",\"mqtt\":{\"host\":\"" + jsonEsc(mHost) + "\",\"port\":" + mPort + ",\"user\":\"" + jsonEsc(mUser) +
       "\",\"connected\":" + (mqtt.connected() ? "true" : "false") + ",\"rc\":" + mqttRc + "}}";
  return j;
}

void netBegin(WebServer& server) {
  web = &server;
  WiFi.setSleep(false);  // lower latency for the UI
  WiFi.setHostname(HOST);
  const uint64_t mac = ESP.getEfuseMac();  // works before Wi-Fi is started
  char id[7];
  snprintf(id, sizeof(id), "%02x%02x%02x", (uint8_t)(mac >> 24), (uint8_t)(mac >> 32), (uint8_t)(mac >> 40));
  devId = id;
  base = "racetrap/" + devId;
  loadPrefs();

  if (ssid.isEmpty() || !connectSta(ssid, pass)) {
    startAp();
    improvBegin("RaceTrap");  // HA offers "Improv via BLE" setup
  }
  MDNS.begin(HOST);
  MDNS.addService("http", "tcp", 80);

  ArduinoOTA.setHostname(HOST);
  ArduinoOTA.onStart([] { Serial.println("OTA: start"); });
  ArduinoOTA.onError([](ota_error_t e) { Serial.printf("OTA: error %u\n", e); });
  ArduinoOTA.begin();

  mqtt.setBufferSize(1024);
  mqtt.setCallback(onMqtt);

  server.on("/api/net", HTTP_GET, [] { web->send(200, "application/json", netStatusJson()); });
  server.on("/api/wifi", HTTP_POST, handleWifi);
  server.on("/api/mqtt", HTTP_POST, handleMqtt);
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpload);
}

void netLoop() {
  ArduinoOTA.handle();

  String s, p;
  if (improvTakePending(s, p)) {
    const bool ok = connectSta(s, p);
    if (ok) saveWifi(s, p);
    improvFinish(ok, ok ? "http://" + WiFi.localIP().toString() + "/" : "");
    if (ok) {
      delay(1000);  // let the BLE notification go out
      safeRestart();  // clean start in STA mode (AP + BLE off)
    }
  }

  if (!ssid.isEmpty()) {
    if (WiFi.status() == WL_CONNECTED) {
      staLostAt = 0;
      if (apOn) stopAp();  // home Wi-Fi is back, fallback AP no longer needed
    } else {
      if (!staLostAt) staLostAt = millis();
      if (millis() - staLostAt > LOST_TO_AP_MS) startAp();  // don't lock the user out
    }
  }
  mqttLoop();
}
