// Host-side tests for detector + lap timer. Run: ./test/host/run.sh
#include <cassert>
#include <cstdio>
#include <cstring>
#include "../../lib/racetrap/src/detector.h"
#include "../../lib/racetrap/src/lap_timer.h"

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
  puts("all tests passed");
}
