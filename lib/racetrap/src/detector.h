#pragma once
// Pure C++ (no Arduino deps) so it can be unit-tested on the host.
#include <cstdint>
#include <cstdlib>
#include <vector>

struct DetectorConfig {
  uint16_t lineX = 80;       // column of the virtual line (pixels)
  uint8_t stripW = 4;        // strip width (pixels)
  uint8_t yMinPct = 0;       // strip vertical range, % of frame height (top..bottom)
  uint8_t yMaxPct = 100;     //   -> crop to the track so people behind it are ignored
  uint8_t pixThresh = 25;    // per-pixel abs difference that counts as "changed"
  uint8_t areaPct = 20;      // % of strip pixels that must change to trigger
  uint8_t maxPct = 100;      // reject crossing if activity ever exceeds this (100 = off)
  uint16_t maxMs = 0;        // reject crossing if line stays occupied longer (0 = off)
  uint16_t cooldownMs = 2000; // min time between two triggers (laps are >= 3 s)
};

// One "something touched the line" episode, kept for the calibration log.
struct PassEvent {
  enum Result : uint8_t { OK, TOO_BIG, TOO_LONG, WEAK, COOLDOWN, STUCK };
  uint32_t startMs = 0;  // first frame with activity
  uint32_t durMs = 0;    // time on the line (same measure as maxMs)
  uint8_t peakPct = 0;   // max activity, compare with areaPct / maxPct
  uint8_t topPct = 0;    // vertical extent of the change at peak, % of frame height
  uint8_t botPct = 0;
  Result result = WEAK;
};

// Watches a narrow vertical strip of a grayscale frame and reports a crossing
// when something enters it. Re-arms only after the strip is clear again AND
// the cooldown elapsed, so a car parked on the line doesn't fire repeatedly.
//
// With size/duration filters on (maxPct < 100 or maxMs > 0) the decision is
// deferred until the object leaves the line, but the reported time is still
// the moment it entered (triggerMs), so lap times stay exact.
class LineDetector {
 public:
  DetectorConfig cfg;
  uint8_t activityPct = 0;
  uint32_t triggerMs = 0;  // entry time of the last accepted crossing
  uint32_t rejected = 0;   // crossings dropped by the filters (for the UI)

  // Log support: after process(), peakFrame = this frame is the strongest of the
  // current episode (grab it as the thumbnail); eventDone = an episode just ended,
  // its summary is in lastEvent. An episode starts at half the trigger threshold,
  // so near misses ("too weak") show up too.
  bool peakFrame = false;
  bool eventDone = false;
  PassEvent lastEvent;

  static constexpr uint32_t kRelearnMs = 5000;  // stuck occupied -> relearn background

  void reset() { bg_.clear(); occupied_ = false; inEvent_ = false; }
  bool occupied() const { return occupied_; }

  // Returns true once per accepted crossing; read triggerMs for its time.
  bool process(const uint8_t* img, int w, int h, uint32_t nowMs) {
    const int sw0 = cfg.stripW ? cfg.stripW : 1;
    int x0 = (int)cfg.lineX - sw0 / 2;
    if (x0 < 0) x0 = 0;
    if (x0 + sw0 > w) x0 = w > sw0 ? w - sw0 : 0;
    const int x1 = x0 + sw0 > w ? w : x0 + sw0;
    int y0 = h * cfg.yMinPct / 100, y1 = h * cfg.yMaxPct / 100;
    if (y1 > h) y1 = h;
    if (y1 <= y0) { y0 = 0; y1 = h; }
    const int sw = x1 - x0, sh = y1 - y0;
    const size_t n = (size_t)sw * sh;

    peakFrame = eventDone = false;
    if (bg_.size() != n || x0 != bgX0_ || y0 != bgY0_) {  // first frame or ROI moved
      learn(img, w, x0, y0, sw, sh);
      inEvent_ = false;
      return false;
    }

    uint32_t changed = 0;
    int top = -1, bot = -1;  // rows where at least half the strip width changed
    for (int y = 0; y < sh; y++) {
      const uint8_t* row = img + (y0 + y) * w + x0;
      const uint8_t* b = &bg_[y * sw];
      int rc = 0;
      for (int x = 0; x < sw; x++)
        if (std::abs((int)row[x] - (int)b[x]) > cfg.pixThresh) rc++;
      changed += rc;
      if (rc * 2 >= sw) { if (top < 0) top = y; bot = y; }
    }
    activityPct = (uint8_t)(changed * 100 / n);

    const uint8_t lo = cfg.areaPct >= 2 ? cfg.areaPct / 2 : 1;  // hysteresis / near-miss level
    if (!inEvent_ && activityPct >= lo) {
      inEvent_ = true;
      ev_ = PassEvent();
      ev_.startMs = nowMs;
      evResolved_ = evCooldown_ = false;
    }
    if (inEvent_ && activityPct > ev_.peakPct) {
      ev_.peakPct = activityPct;
      ev_.topPct = top < 0 ? 0 : (uint8_t)((y0 + top) * 100 / h);
      ev_.botPct = bot < 0 ? 0 : (uint8_t)((y0 + bot + 1) * 100 / h);
      peakFrame = true;
    }

    const bool filtered = cfg.maxPct < 100 || cfg.maxMs > 0;
    bool trigger = false;

    if (!occupied_) {
      if (activityPct >= cfg.areaPct) {
        if (!everTriggered_ || nowMs - lastTrigMs_ >= cfg.cooldownMs) {
          occupied_ = true;
          entryMs_ = nowMs;
          peakPct_ = activityPct;
          if (!filtered) { trigger = accept(entryMs_); resolve(PassEvent::OK); }
        } else {
          evCooldown_ = true;
        }
      }
    } else {
      if (activityPct > peakPct_) peakPct_ = activityPct;
      if (activityPct < lo) {  // hysteresis: object has left the line
        occupied_ = false;
        ev_.durMs = nowMs - entryMs_;
        if (filtered) {
          const bool tooBig = peakPct_ > cfg.maxPct;
          const bool tooSlow = cfg.maxMs && nowMs - entryMs_ > cfg.maxMs;
          if (tooBig || tooSlow) { rejected++; resolve(tooBig ? PassEvent::TOO_BIG : PassEvent::TOO_LONG); }
          else { trigger = accept(entryMs_); resolve(PassEvent::OK); }
        }
      } else if (nowMs - entryMs_ > kRelearnMs) {
        // Something stopped on the line (bag, person standing): treat it as new background.
        // (Without filters it was already counted on entry.)
        if (filtered) rejected++;
        resolve(PassEvent::STUCK);
        ev_.durMs = nowMs - entryMs_;
        finishEvent();
        learn(img, w, x0, y0, sw, sh);
        return false;
      }
    }

    if (inEvent_ && !occupied_ && activityPct < lo) {
      if (!evResolved_) {
        ev_.result = evCooldown_ ? PassEvent::COOLDOWN : PassEvent::WEAK;
        ev_.durMs = nowMs - ev_.startMs;
      }
      finishEvent();
    }

    // Adapt background slowly to lighting changes, but never to the object itself.
    if (!occupied_ && !trigger) {
      for (int y = 0; y < sh; y++) {
        const uint8_t* row = img + (y0 + y) * w + x0;
        uint8_t* b = &bg_[y * sw];
        for (int x = 0; x < sw; x++) b[x] = (uint8_t)((b[x] * 7 + row[x] + 4) / 8);
      }
    }
    return trigger;
  }

 private:
  void resolve(PassEvent::Result r) { ev_.result = r; evResolved_ = true; }
  void finishEvent() { inEvent_ = false; eventDone = true; lastEvent = ev_; }

  bool accept(uint32_t t) {
    triggerMs = t;
    lastTrigMs_ = t;
    everTriggered_ = true;
    return true;
  }

  void learn(const uint8_t* img, int w, int x0, int y0, int sw, int sh) {
    bg_.resize((size_t)sw * sh);
    for (int y = 0; y < sh; y++)
      for (int x = 0; x < sw; x++) bg_[y * sw + x] = img[(y0 + y) * w + x0 + x];
    bgX0_ = x0;
    bgY0_ = y0;
    occupied_ = false;
    activityPct = 0;
  }

  std::vector<uint8_t> bg_;
  int bgX0_ = -1, bgY0_ = -1;
  bool occupied_ = false;
  bool everTriggered_ = false;
  uint32_t lastTrigMs_ = 0, entryMs_ = 0;
  uint8_t peakPct_ = 0;
  bool inEvent_ = false, evResolved_ = false, evCooldown_ = false;
  PassEvent ev_;
};
