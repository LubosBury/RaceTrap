#pragma once
// Pure C++ (no Arduino deps) so it can be unit-tested on the host.
#include <cstdint>
#include <cstdlib>
#include <vector>

struct DetectorConfig {
  uint16_t lineX = 80;       // column of the virtual line (pixels)
  uint8_t stripW = 4;        // strip width (pixels)
  uint8_t pixThresh = 25;    // per-pixel abs difference that counts as "changed"
  uint8_t areaPct = 20;      // % of strip pixels that must change to trigger
  uint16_t cooldownMs = 500; // min time between two triggers
};

// Watches a narrow vertical strip of a grayscale frame and reports a trigger
// when something enters it. Re-arms only after the strip is clear again AND
// the cooldown elapsed, so a car parked on the line doesn't fire repeatedly.
class LineDetector {
 public:
  DetectorConfig cfg;

  void reset() { bg_.clear(); occupied_ = false; }

  // Returns true exactly once per crossing.
  bool process(const uint8_t* img, int w, int h, uint32_t nowMs) {
    int x0 = (int)cfg.lineX - cfg.stripW / 2;
    if (x0 < 0) x0 = 0;
    int x1 = x0 + (cfg.stripW ? cfg.stripW : 1);
    if (x1 > w) { x1 = w; x0 = w - (cfg.stripW ? cfg.stripW : 1); if (x0 < 0) x0 = 0; }
    const int sw = x1 - x0;
    const size_t n = (size_t)sw * h;

    if (bg_.size() != n || x0 != bgX0_) {  // first frame or line moved
      bg_.resize(n);
      for (int y = 0; y < h; y++)
        for (int x = 0; x < sw; x++) bg_[y * sw + x] = img[y * w + x0 + x];
      bgX0_ = x0;
      occupied_ = false;
      activityPct = 0;
      return false;
    }

    uint32_t changed = 0;
    for (int y = 0; y < h; y++) {
      const uint8_t* row = img + y * w + x0;
      for (int x = 0; x < sw; x++)
        if (std::abs((int)row[x] - (int)bg_[y * sw + x]) > cfg.pixThresh) changed++;
    }
    activityPct = (uint8_t)(changed * 100 / n);

    bool trigger = false;
    if (!occupied_) {
      if (activityPct >= cfg.areaPct && (!everTriggered_ || nowMs - lastTrigMs_ >= cfg.cooldownMs)) {
        trigger = true;
        occupied_ = true;
        everTriggered_ = true;
        lastTrigMs_ = nowMs;
      }
    } else if (activityPct < cfg.areaPct / 2) {
      occupied_ = false;  // hysteresis: car has left the line
    }

    // Adapt background slowly to lighting changes, but never to the car itself.
    if (!occupied_ && !trigger) {
      for (int y = 0; y < h; y++) {
        const uint8_t* row = img + y * w + x0;
        for (int x = 0; x < sw; x++) {
          uint8_t& b = bg_[y * sw + x];
          b = (uint8_t)((b * 7 + row[x] + 4) / 8);
        }
      }
    }
    return trigger;
  }

  uint8_t activityPct = 0;
  bool occupied() const { return occupied_; }

 private:
  std::vector<uint8_t> bg_;
  int bgX0_ = -1;
  bool occupied_ = false;
  bool everTriggered_ = false;
  uint32_t lastTrigMs_ = 0;
};
