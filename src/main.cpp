// RaceTrap – RC lap timer on an ESP32 camera board (see camera_pins.h)
#include <Arduino.h>
#include <Preferences.h>
#include <WebServer.h>
#include <esp_camera.h>
#include <esp_timer.h>
#include <img_converters.h>

#include "detector.h"
#include "lap_timer.h"
#include "standings.h"
#include "net.h"
#include "web_ui.h"


#include "camera_pins.h"

static const int FW = 160, FH = 120;  // QQVGA

static WebServer server(80);
static Preferences prefs;
static LineDetector detector;
static LapTimer timer;
static SemaphoreHandle_t lock;
static TaskHandle_t detectHandle = nullptr;

static uint8_t preview[FW * FH];  // last frame copy for /snapshot.jpg
static float fps = 0;
static uint32_t crossings = 0;    // lets the UI beep on every crossing
static uint32_t resets = 0;       // lets MQTT notice a reset
static Standings standings;       // racers + recorded runs (guarded by lock)
static bool runRecorded = false;  // current run already stored?
static uint32_t standingsRev = 0; // bumps on every change, UI/MQTT refresh on it

// ---------- pass log for calibration (guarded by lock) ----------
// Every episode on the line with its verdict, the thresholds at that moment
// and the strongest frame of it, so the user sees what fired / why not.
struct LogEntry {
  uint32_t id = 0;
  PassEvent ev;
  uint8_t area, maxp; uint16_t maxms, cool;
};
static const int LOG_N = 16;
static LogEntry logRing[LOG_N];
static uint8_t* logImg = nullptr;   // LOG_N frames (PSRAM)
static uint8_t* peakImg = nullptr;  // strongest frame of the running episode
static uint32_t logSeq = 0;

static String jsonEsc(const std::string& s) {
  String o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if ((uint8_t)c >= 0x20) o += c;
  }
  return o;
}

// ---------- racers persistence (call WITHOUT the lock held) ----------
static void saveStandings() {
  xSemaphoreTake(lock, portMAX_DELAY);
  const std::string rs = standings.racersStr(), us = standings.runsStr();
  const int cur = standings.current;
  xSemaphoreGive(lock);
  prefs.begin("race", false);
  prefs.putString("racers", rs.c_str());
  prefs.putBytes("runs", us.data(), us.size());
  prefs.putInt("cur", cur);
  prefs.end();
}

static void loadStandings() {
  prefs.begin("race", true);
  const String rs = prefs.getString("racers", "");
  std::string us(prefs.getBytesLength("runs"), '\0');
  if (!us.empty()) prefs.getBytes("runs", &us[0], us.size());
  const int cur = prefs.getInt("cur", -1);
  prefs.end();
  standings.load(rs.c_str(), us, cur);
}

// Stores the run under the current racer: when the timer finishes, or on reset
// in unlimited-laps mode. Caller holds the lock. Returns true if something was stored.
static bool recordRunLocked() {
  if (runRecorded || timer.laps().empty()) return false;
  runRecorded = true;
  if (!standings.record(timer.laps())) return false;
  standingsRev++;
  return true;
}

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
  detector.cfg.cooldownMs = prefs.getUShort("cool", 2000);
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
      if (detector.peakFrame && peakImg) memcpy(peakImg, fb->buf, FW * FH);
      if (detector.eventDone) {
        LogEntry& e = logRing[++logSeq % LOG_N];
        e.id = logSeq;
        e.ev = detector.lastEvent;
        e.area = detector.cfg.areaPct; e.maxp = detector.cfg.maxPct;
        e.maxms = detector.cfg.maxMs; e.cool = detector.cfg.cooldownMs;
        if (logImg && peakImg) memcpy(logImg + (logSeq % LOG_N) * FW * FH, peakImg, FW * FH);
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
  j += ",\"rev\":";       j += standingsRev;
  j += ",\"lseq\":";      j += logSeq;
  j += ",\"racer\":\"";  j += standings.current >= 0 ? jsonEsc(standings.racers[standings.current]) : String("");
  j += "\"";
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
  resetRace();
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
  c.stripW = argOr("stripW", c.stripW, 1, 64);
  c.pixThresh = argOr("pix", c.pixThresh, 1, 255);
  c.areaPct = argOr("area", c.areaPct, 1, 100);
  c.cooldownMs = argOr("cool", c.cooldownMs, 0, 60000);
  c.yMinPct = argOr("ymin", c.yMinPct, 0, 99);
  c.yMaxPct = argOr("ymax", c.yMaxPct, 1, 100);
  c.maxPct = argOr("maxp", c.maxPct, 1, 100);
  c.maxMs = argOr("maxms", c.maxMs, 0, 5000);
  timer.targetLaps = argOr("laps", timer.targetLaps, 0, 99);
  xSemaphoreGive(lock);
  saveConfig();
  server.send(204);
}

// One scratch frame for JPEG encoding, shared by the HTTP handlers (they all run
// in loop(), one at a time). Classic ESP32 DRAM can't afford two.
static uint8_t copy[FW * FH];

static void handleSnapshot() {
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

// GET /api/log -> newest first; POST /api/log?clear=1
static void handleLog() {
  if (server.method() == HTTP_POST) {
    xSemaphoreTake(lock, portMAX_DELAY);
    for (auto& e : logRing) e.id = 0;
    logSeq++;  // UI refreshes on seq change
    xSemaphoreGive(lock);
    server.send(204);
    return;
  }
  const uint32_t now = esp_timer_get_time() / 1000;
  String j;
  j.reserve(2048);
  xSemaphoreTake(lock, portMAX_DELAY);
  j += "{\"seq\":"; j += logSeq; j += ",\"img\":"; j += logImg ? 1 : 0; j += ",\"ev\":[";
  bool first = true;
  for (int k = 0; k < LOG_N; k++) {
    const LogEntry& e = logRing[(logSeq - k + LOG_N * 2) % LOG_N];
    if (!e.id || e.id + LOG_N <= logSeq) continue;
    if (!first) j += ',';
    first = false;
    j += "{\"id\":"; j += e.id;
    j += ",\"ago\":"; j += now - e.ev.startMs;
    j += ",\"res\":"; j += (int)e.ev.result;
    j += ",\"peak\":"; j += e.ev.peakPct;
    j += ",\"dur\":"; j += e.ev.durMs;
    j += ",\"top\":"; j += e.ev.topPct;
    j += ",\"bot\":"; j += e.ev.botPct;
    j += ",\"area\":"; j += e.area;
    j += ",\"maxp\":"; j += e.maxp;
    j += ",\"maxms\":"; j += e.maxms;
    j += ",\"cool\":"; j += e.cool;
    j += '}';
  }
  j += "]}";
  xSemaphoreGive(lock);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

// GET /api/log.jpg?id=N -> strongest frame of that pass
static void handleLogImg() {
  const uint32_t id = server.arg("id").toInt();
  bool ok = false;
  xSemaphoreTake(lock, portMAX_DELAY);
  const LogEntry& e = logRing[id % LOG_N];
  if (logImg && id && e.id == id) {
    memcpy(copy, logImg + (id % LOG_N) * FW * FH, sizeof(copy));
    ok = true;
  }
  xSemaphoreGive(lock);
  if (!ok) { server.send(404, "text/plain", "gone"); return; }
  uint8_t* jpg = nullptr;
  size_t len = 0;
  if (!fmt2jpg(copy, sizeof(copy), FW, FH, PIXFORMAT_GRAYSCALE, 80, &jpg, &len)) {
    server.send(500, "text/plain", "jpeg failed");
    return;
  }
  server.sendHeader("Cache-Control", "max-age=3600");  // a given id never changes
  server.send_P(200, "image/jpeg", (const char*)jpg, len);
  free(jpg);
}

static void handleRacersGet() {
  String j;
  j.reserve(2048);
  xSemaphoreTake(lock, portMAX_DELAY);
  j += "{\"rev\":"; j += standingsRev;
  j += ",\"current\":"; j += standings.current;
  j += ",\"next\":"; j += standings.next();
  j += ",\"racers\":[";
  for (size_t i = 0; i < standings.racers.size(); i++) {
    if (i) j += ',';
    j += '"'; j += jsonEsc(standings.racers[i]); j += '"';
  }
  j += "],\"runs\":[";
  for (size_t i = 0; i < standings.runs.size(); i++) {
    const Run& r = standings.runs[i];
    if (i) j += ',';
    j += '['; j += r.racer; j += ",[";
    for (size_t k = 0; k < r.laps.size(); k++) { if (k) j += ','; j += r.laps[k]; }
    j += "]]";
  }
  j += "]}";
  xSemaphoreGive(lock);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

// POST /api/racers  add=<name> | del=<i> | cur=<i> | next=1 | undo=1 | clear=1
static void handleRacersPost() {
  xSemaphoreTake(lock, portMAX_DELAY);
  if (server.hasArg("add")) standings.add(server.arg("add").c_str());
  if (server.hasArg("del")) standings.remove(server.arg("del").toInt());
  if (server.hasArg("cur")) standings.select(server.arg("cur").toInt());
  if (server.hasArg("next")) {  // finish this run (unlimited mode), hand over to the next racer, fresh start
    if (timer.targetLaps == 0) recordRunLocked();
    standings.select(standings.next());
    timer.reset();
    runRecorded = false;
    resets++;
  }
  if (server.hasArg("undo")) standings.undoLast();
  if (server.hasArg("clear")) standings.clearRuns();
  standingsRev++;
  xSemaphoreGive(lock);
  saveStandings();
  server.send(204);
}

RaceSnapshot getRaceSnapshot() {
  RaceSnapshot r;
  static const char* names[] = {"armed", "running", "finished"};
  xSemaphoreTake(lock, portMAX_DELAY);
  r.state = names[timer.state()];
  r.laps = timer.laps();
  r.elapsedMs = timer.elapsedMs(esp_timer_get_time());
  r.crossings = crossings + resets + standingsRev;
  r.racer = standings.current >= 0 ? standings.racers[standings.current].c_str() : "";
  const int ld = standings.leader();
  r.leader = ld >= 0 ? standings.racers[ld].c_str() : "";
  xSemaphoreGive(lock);
  return r;
}

void stopCamera() {
  if (detectHandle) vTaskSuspend(detectHandle);
  delay(100);  // let an in-flight frame finish
  esp_camera_deinit();
}

void resetRace() {
  xSemaphoreTake(lock, portMAX_DELAY);
  const bool stored = timer.targetLaps == 0 && recordRunLocked();  // unlimited mode: reset ends the run
  timer.reset();
  runRecorded = false;
  resets++;
  xSemaphoreGive(lock);
  if (stored) saveStandings();
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.printf("\nRaceTrap on %s rev %d, %d cores, flash %u MB, PSRAM %u KB\n", ESP.getChipModel(),
                ESP.getChipRevision(), ESP.getChipCores(), (unsigned)(ESP.getFlashChipSize() >> 20), (unsigned)(ESP.getPsramSize() >> 10));
  lock = xSemaphoreCreateMutex();
  if (psramFound()) {
    logImg = (uint8_t*)ps_malloc(LOG_N * FW * FH);
    peakImg = (uint8_t*)ps_malloc(FW * FH);
  }
  loadConfig();
  loadStandings();
  if (!initCamera()) {
    Serial.println("Camera init failed – check ribbon cable / board env in platformio.ini. Rebooting.");
    delay(3000);
    ESP.restart();
  }
  netBegin(server);

  server.on("/", [] { server.send_P(200, "text/html", INDEX_HTML); });
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/reset", HTTP_POST, handleReset);
  server.on("/api/config", HTTP_POST, handleConfig);
  server.on("/snapshot.jpg", HTTP_GET, handleSnapshot);
  server.on("/api/log", handleLog);
  server.on("/api/log.jpg", HTTP_GET, handleLogImg);
  server.on("/api/racers", HTTP_GET, handleRacersGet);
  server.on("/api/racers", HTTP_POST, handleRacersPost);
  server.begin();

  // Detection on core 1 next to loop(); Wi-Fi stack lives on core 0.
  xTaskCreatePinnedToCore(detectTask, "detect", 8192, nullptr, 2, &detectHandle, 1);
}

void loop() {
  // Store a finished run under the current racer.
  xSemaphoreTake(lock, portMAX_DELAY);
  const bool stored = timer.state() == LapTimer::FINISHED && recordRunLocked();
  xSemaphoreGive(lock);
  if (stored) saveStandings();

  server.handleClient();
  netLoop();
  delay(1);
}
