// RaceTrap – RC lap timer on an ESP32 camera board (see camera_pins.h)
#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_camera.h>
#include <esp_timer.h>
#include <img_converters.h>

#include "detector.h"
#include "lap_timer.h"
#include "web_ui.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#include "camera_pins.h"

static const int FW = 160, FH = 120;  // QQVGA

static WebServer server(80);
static Preferences prefs;
static LineDetector detector;
static LapTimer timer;
static SemaphoreHandle_t lock;

static uint8_t preview[FW * FH];  // last frame copy for /snapshot.jpg
static float fps = 0;
static uint32_t crossings = 0;    // lets the UI beep on every crossing

// ---------- config persistence ----------
static void loadConfig() {
  prefs.begin("racetrap", true);
  detector.cfg.lineX = prefs.getUShort("lineX", 80);
  detector.cfg.stripW = prefs.getUChar("stripW", 4);
  detector.cfg.pixThresh = prefs.getUChar("pix", 25);
  detector.cfg.areaPct = prefs.getUChar("area", 20);
  detector.cfg.yMinPct = prefs.getUChar("ymin", 0);
  detector.cfg.yMaxPct = prefs.getUChar("ymax", 100);
  detector.cfg.maxPct = prefs.getUChar("maxp", 100);
  detector.cfg.maxMs = prefs.getUShort("maxms", 0);
  detector.cfg.cooldownMs = prefs.getUShort("cool", 500);
  timer.targetLaps = prefs.getUChar("laps", 1);
  prefs.end();
}

static void saveConfig() {
  prefs.begin("racetrap", false);
  prefs.putUShort("lineX", detector.cfg.lineX);
  prefs.putUChar("stripW", detector.cfg.stripW);
  prefs.putUChar("pix", detector.cfg.pixThresh);
  prefs.putUChar("area", detector.cfg.areaPct);
  prefs.putUChar("ymin", detector.cfg.yMinPct);
  prefs.putUChar("ymax", detector.cfg.yMaxPct);
  prefs.putUChar("maxp", detector.cfg.maxPct);
  prefs.putUShort("maxms", detector.cfg.maxMs);
  prefs.putUShort("cool", detector.cfg.cooldownMs);
  prefs.putUChar("laps", timer.targetLaps);
  prefs.end();
}

// ---------- camera ----------
static bool initCamera() {
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  c.pin_d0 = Y2_GPIO_NUM; c.pin_d1 = Y3_GPIO_NUM; c.pin_d2 = Y4_GPIO_NUM; c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM; c.pin_d5 = Y7_GPIO_NUM; c.pin_d6 = Y8_GPIO_NUM; c.pin_d7 = Y9_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM; c.pin_pclk = PCLK_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM; c.pin_href = HREF_GPIO_NUM;
  c.pin_sccb_sda = SIOD_GPIO_NUM; c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.pin_pwdn = PWDN_GPIO_NUM; c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_GRAYSCALE;
  c.frame_size = FRAMESIZE_QQVGA;
  c.fb_count = 2;
  c.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;  // QQVGA gray fits DRAM
  c.grab_mode = CAMERA_GRAB_LATEST;  // always process the freshest frame
  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("esp_camera_init failed: 0x%x\n", err);
    return false;
  }
  sensor_t* s = esp_camera_sensor_get();
  Serial.printf("Camera sensor PID 0x%02x (OV2640=0x26, OV3660=0x36, OV5640=0x56)\n", s->id.PID);
  // Auto exposure stays on; the detector's background adapts to slow changes.
  return true;
}

// Runs detection on every frame, independently of the web server.
static void detectTask(void*) {
  uint32_t frames = 0, fpsT0 = millis(), lastPreview = 0;
  for (;;) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) { delay(5); continue; }
    const int64_t nowUs = esp_timer_get_time();
    if (fb->width == FW && fb->height == FH) {
      xSemaphoreTake(lock, portMAX_DELAY);
      if (detector.process(fb->buf, FW, FH, (uint32_t)(nowUs / 1000))) {
        timer.onCross((int64_t)detector.triggerMs * 1000);  // entry time, not decision time
        crossings++;
      }
      if (millis() - lastPreview > 200) {
        memcpy(preview, fb->buf, sizeof(preview));
        lastPreview = millis();
      }
      xSemaphoreGive(lock);
    }
    esp_camera_fb_return(fb);
    frames++;
    if (millis() - fpsT0 >= 1000) {
      fps = frames * 1000.0f / (millis() - fpsT0);
      frames = 0;
      fpsT0 = millis();
    }
  }
}

// ---------- web ----------
static void handleState() {
  const int64_t nowUs = esp_timer_get_time();
  String j;
  j.reserve(1024);
  xSemaphoreTake(lock, portMAX_DELAY);
  static const char* names[] = {"armed", "running", "finished"};
  j += "{\"state\":\"";  j += names[timer.state()];
  j += "\",\"elapsed\":"; j += timer.elapsedMs(nowUs);
  j += ",\"lap\":";       j += timer.currentLapMs(nowUs);
  j += ",\"crossings\":"; j += crossings;
  j += ",\"activity\":";  j += detector.activityPct;
  j += ",\"rejected\":";  j += detector.rejected;
  j += ",\"fps\":";       j += String(fps, 1);
  j += ",\"laps\":[";
  const auto& laps = timer.laps();
  for (size_t i = 0; i < laps.size(); i++) { if (i) j += ','; j += laps[i]; }
  j += "],\"cfg\":{\"lineX\":"; j += detector.cfg.lineX;
  j += ",\"stripW\":";   j += detector.cfg.stripW;
  j += ",\"pix\":";      j += detector.cfg.pixThresh;
  j += ",\"area\":";     j += detector.cfg.areaPct;
  j += ",\"cool\":";     j += detector.cfg.cooldownMs;
  j += ",\"ymin\":";     j += detector.cfg.yMinPct;
  j += ",\"ymax\":";     j += detector.cfg.yMaxPct;
  j += ",\"maxp\":";     j += detector.cfg.maxPct;
  j += ",\"maxms\":";    j += detector.cfg.maxMs;
  j += ",\"laps\":";     j += timer.targetLaps;
  j += ",\"w\":";        j += FW;
  j += ",\"h\":";        j += FH;
  j += "}}";
  xSemaphoreGive(lock);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

static void handleReset() {
  xSemaphoreTake(lock, portMAX_DELAY);
  timer.reset();
  xSemaphoreGive(lock);
  server.send(204);
}

static long argOr(const char* name, long def, long lo, long hi) {
  if (!server.hasArg(name)) return def;
  return constrain(server.arg(name).toInt(), lo, hi);
}

static void handleConfig() {
  xSemaphoreTake(lock, portMAX_DELAY);
  DetectorConfig& c = detector.cfg;
  c.lineX = argOr("lineX", c.lineX, 0, FW - 1);
  c.stripW = argOr("stripW", c.stripW, 1, 32);
  c.pixThresh = argOr("pix", c.pixThresh, 1, 255);
  c.areaPct = argOr("area", c.areaPct, 1, 100);
  c.cooldownMs = argOr("cool", c.cooldownMs, 0, 10000);
  c.yMinPct = argOr("ymin", c.yMinPct, 0, 99);
  c.yMaxPct = argOr("ymax", c.yMaxPct, 1, 100);
  c.maxPct = argOr("maxp", c.maxPct, 1, 100);
  c.maxMs = argOr("maxms", c.maxMs, 0, 5000);
  timer.targetLaps = argOr("laps", timer.targetLaps, 0, 99);
  xSemaphoreGive(lock);
  saveConfig();
  server.send(204);
}

static void handleSnapshot() {
  static uint8_t copy[FW * FH];
  xSemaphoreTake(lock, portMAX_DELAY);
  memcpy(copy, preview, sizeof(copy));
  xSemaphoreGive(lock);
  uint8_t* jpg = nullptr;
  size_t len = 0;
  if (!fmt2jpg(copy, sizeof(copy), FW, FH, PIXFORMAT_GRAYSCALE, 80, &jpg, &len)) {
    server.send(500, "text/plain", "jpeg failed");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "image/jpeg", (const char*)jpg, len);
  free(jpg);
}

static void initWifi() {
  WiFi.setSleep(false);  // lower latency for the UI
#ifdef WIFI_SSID
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Wi-Fi");
  for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) { delay(250); Serial.print('.'); }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("UI: http://%s  (http://racetrap.local)\n", WiFi.localIP().toString().c_str());
    MDNS.begin("racetrap");
    return;
  }
  Serial.println("Wi-Fi failed, falling back to AP mode");
#endif
  WiFi.mode(WIFI_AP);
  WiFi.softAP("RaceTrap", "racetrap123");
  Serial.printf("AP 'RaceTrap' / racetrap123, UI: http://%s\n", WiFi.softAPIP().toString().c_str());
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.printf("\nRaceTrap on %s rev %d, %d cores, flash %u MB, PSRAM %u KB\n", ESP.getChipModel(),
                ESP.getChipRevision(), ESP.getChipCores(), ESP.getFlashChipSize() >> 20, ESP.getPsramSize() >> 10);
  lock = xSemaphoreCreateMutex();
  loadConfig();
  if (!initCamera()) {
    Serial.println("Camera init failed – check ribbon cable / board env in platformio.ini. Rebooting.");
    delay(3000);
    ESP.restart();
  }
  initWifi();

  server.on("/", [] { server.send_P(200, "text/html", INDEX_HTML); });
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/reset", HTTP_POST, handleReset);
  server.on("/api/config", HTTP_POST, handleConfig);
  server.on("/snapshot.jpg", HTTP_GET, handleSnapshot);
  server.begin();

  // Detection on core 1 next to loop(); Wi-Fi stack lives on core 0.
  xTaskCreatePinnedToCore(detectTask, "detect", 8192, nullptr, 2, nullptr, 1);
}

void loop() {
  server.handleClient();
  delay(1);
}
