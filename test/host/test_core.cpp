// Host-side tests for detector + lap timer. Run: ./test/host/run.sh
#include <cassert>
#include <cstdio>
#include <cstring>
#include "../../lib/racetrap/src/detector.h"
#include "../../lib/racetrap/src/lap_timer.h"
#include "../../lib/racetrap/src/standings.h"

static const int W = 160, H = 120;

static void frame(uint8_t* img, int carX) {  // gray bg 100, dark "car" 20px wide
  memset(img, 100, W * H);
  if (carX < 0) return;
  for (int y = 30; y < 90; y++)
    for (int x = carX; x < carX + 20 && x < W; x++) img[y * W + x] = 20;
}

static int drive(LineDetector& d, uint32_t& t, int step, int dtMs) {
  uint8_t img[W * H];
  int triggers = 0;
  for (int x = -20; x < W; x += step) {
    frame(img, x < 0 ? -1 : x);
    triggers += d.process(img, W, H, t);
    t += dtMs;
  }
  frame(img, -1);
  for (int i = 0; i < 5; i++) { triggers += d.process(img, W, H, t); t += dtMs; }
  return triggers;
}

int main() {
  uint8_t img[W * H];
  // one pass = exactly one trigger
  { LineDetector d; uint32_t t = 0; frame(img, -1); d.process(img, W, H, t);
    assert(drive(d, t, 4, 33) == 1); }
  // two passes separated by > cooldown = two triggers
  { LineDetector d; uint32_t t = 0; frame(img, -1); d.process(img, W, H, t);
    int n = drive(d, t, 4, 33); t += 1000; n += drive(d, t, 4, 33);
    assert(n == 2); }
  // car parked on the line fires once only
  { LineDetector d; uint32_t t = 0; frame(img, -1); d.process(img, W, H, t);
    frame(img, 75); int n = 0;
    for (int i = 0; i < 100; i++) { n += d.process(img, W, H, t); t += 33; }
    assert(n == 1); }
  // slow global lighting change doesn't trigger
  { LineDetector d; uint32_t t = 0; int n = 0;
    for (int b = 100; b < 160; b++) { memset(img, b, W * H); n += d.process(img, W, H, t); t += 33; }
    assert(n == 0); }
  // --- filters: car = small & fast near the floor, person = tall & slow ---
  auto blob = [&](uint8_t* im, int x, int y0, int y1, int bw) {
    memset(im, 100, W * H);
    if (x < 0) return;
    for (int y = y0; y < y1; y++) for (int xx = x; xx < x + bw && xx < W; xx++) im[y * W + xx] = 20;
  };
  auto pass = [&](LineDetector& d, uint32_t& t, int y0, int y1, int bw, int step) {
    int n = 0;
    for (int x = -bw; x < W; x += step) { blob(img, x, y0, y1, bw); n += d.process(img, W, H, t); t += 33; }
    blob(img, -1, 0, 0, 0);
    for (int i = 0; i < 5; i++) { n += d.process(img, W, H, t); t += 33; }
    return n;
  };
  // ROI cropped to the floor: a person passing only above it is ignored
  { LineDetector d; d.cfg.yMinPct = 60; uint32_t t = 0; blob(img, -1, 0, 0, 0); d.process(img, W, H, t);
    assert(pass(d, t, 0, 60, 30, 2) == 0);
    t += 1000; assert(pass(d, t, 80, 110, 20, 6) == 1); }
  // size filter: tall person rejected, small car accepted
  { LineDetector d; d.cfg.maxPct = 60; uint32_t t = 0; blob(img, -1, 0, 0, 0); d.process(img, W, H, t);
    assert(pass(d, t, 0, 120, 30, 2) == 0 && d.rejected == 1);
    t += 1000; assert(pass(d, t, 80, 110, 20, 6) == 1); }
  // duration filter: slow person rejected, fast car accepted, time = entry time
  { LineDetector d; d.cfg.maxMs = 400; uint32_t t = 0; blob(img, -1, 0, 0, 0); d.process(img, W, H, t);
    assert(pass(d, t, 80, 110, 20, 1) == 0 && d.rejected == 1);  // ~1 s on the line
    t += 1000; uint32_t start = t;
    int n = pass(d, t, 80, 110, 20, 6);
    assert(n == 1);
    // car (20px, step 6) reaches the line (x~78) after ~(78+20)/6 frames
    assert(d.triggerMs > start && d.triggerMs < start + 20 * 33); }
  // object left on the line is relearned as background after kRelearnMs
  { LineDetector d; uint32_t t = 0; blob(img, -1, 0, 0, 0); d.process(img, W, H, t);
    blob(img, 70, 0, 120, 30); int n = 0;
    for (int i = 0; i < 200; i++) { n += d.process(img, W, H, t); t += 33; }
    assert(n == 1 && !d.occupied()); }

  // --- pass log ---
  auto logPass = [&](LineDetector& d, uint32_t& t, int y0, int y1, int bw, int step, PassEvent& out) {
    int events = 0;
    for (int x = -bw; x < W; x += step) { blob(img, x, y0, y1, bw); d.process(img, W, H, t);
      if (d.eventDone) { events++; out = d.lastEvent; } t += 33; }
    blob(img, -1, 0, 0, 0);
    for (int i = 0; i < 5; i++) { d.process(img, W, H, t); if (d.eventDone) { events++; out = d.lastEvent; } t += 33; }
    return events;
  };
  { LineDetector d; d.cfg.maxPct = 60; d.cfg.maxMs = 400; uint32_t t = 0; blob(img, -1, 0, 0, 0); d.process(img, W, H, t);
    PassEvent e;
    // car: accepted, low on the frame
    assert(logPass(d, t, 80, 110, 20, 6, e) == 1 && e.result == PassEvent::OK);
    assert(e.peakPct >= 20 && e.topPct >= 65 && e.topPct <= 68 && e.botPct >= 90 && e.botPct <= 92 && e.durMs < 400);
    // person: tall -> too big, extent covers the whole frame
    t += 3000; assert(logPass(d, t, 0, 120, 30, 6, e) == 1 && e.result == PassEvent::TOO_BIG);
    assert(e.peakPct == 100 && e.topPct == 0 && e.botPct == 100);
    // slow car -> too long
    t += 3000; assert(logPass(d, t, 80, 110, 20, 1, e) == 1 && e.result == PassEvent::TOO_LONG && e.durMs > 400);
    // tiny object: 14 % of the strip (half of 20 % threshold < 14 < 20) -> weak, not counted
    t += 3000; assert(logPass(d, t, 100, 117, 20, 6, e) == 1 && e.result == PassEvent::WEAK && e.peakPct < 20);
    // second car right after the first one -> cooldown
    t += 3000; assert(logPass(d, t, 80, 110, 20, 6, e) == 1 && e.result == PassEvent::OK);
    assert(logPass(d, t, 80, 110, 20, 6, e) == 1 && e.result == PassEvent::COOLDOWN); }
  // object left on the line -> stuck
  { LineDetector d; uint32_t t = 0; blob(img, -1, 0, 0, 0); d.process(img, W, H, t);
    blob(img, 70, 80, 110, 30); bool done = false; PassEvent e;
    for (int i = 0; i < 200; i++) { d.process(img, W, H, t); if (d.eventDone) { done = true; e = d.lastEvent; } t += 33; }
    assert(done && e.result == PassEvent::STUCK); }

  // lap timer: start/stop with 1 lap
  { LapTimer lt; lt.onCross(1000000); assert(lt.state() == LapTimer::RUNNING);
    assert(lt.elapsedMs(2500000) == 1500);
    lt.onCross(13345000); assert(lt.state() == LapTimer::FINISHED);
    assert(lt.laps().size() == 1 && lt.laps()[0] == 12345);
    lt.onCross(20000000); assert(lt.laps().size() == 1);
    assert(lt.elapsedMs(99000000) == 12345); }
  // unlimited laps
  { LapTimer lt; lt.targetLaps = 0; for (int i = 0; i < 4; i++) lt.onCross(i * 5000000LL);
    assert(lt.state() == LapTimer::RUNNING && lt.laps().size() == 3 && lt.laps()[2] == 5000); }
  // standings: add, record, leader, rotate, remove, persistence
  { Standings s;
    assert(s.add("  Luboš ") && s.racers[0] == "Luboš" && s.current == 0);
    assert(s.add("Ema;1") && s.racers[1] == "Ema 1");
    assert(!s.add("   "));
    assert(s.record({5000, 4800}));
    s.select(s.next()); assert(s.current == 1);
    assert(s.record({4700}));
    assert(s.leader() == 1);
    assert(s.runs[0].total() == 9800);
    Standings t; t.load(s.racersStr(), s.runsStr(), s.current);
    assert(t.racers == s.racers && t.runs.size() == 2 && t.runs[0].laps[1] == 4800 && t.current == 1);
    s.remove(0);
    assert(s.racers.size() == 1 && s.runs.size() == 1 && s.runs[0].racer == 0 && s.current == 0);
    s.remove(0); assert(s.current == -1 && s.runs.empty());
    assert(!s.record({1000})); }
  puts("all tests passed");
}
