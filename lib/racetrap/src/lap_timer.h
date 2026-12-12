#pragma once
#include <cstdint>
#include <vector>

// 1st crossing starts the clock, each next crossing closes a lap.
// Stops automatically after `targetLaps` (0 = unlimited).
class LapTimer {
 public:
  enum State : uint8_t { ARMED, RUNNING, FINISHED };
  static constexpr size_t kMaxLaps = 100;

  uint8_t targetLaps = 1;

  void reset() { state_ = ARMED; laps_.clear(); }

  void onCross(int64_t us) {
    if (state_ == FINISHED) return;
    if (state_ == ARMED) {
      startUs_ = lastUs_ = us;
      state_ = RUNNING;
      return;
    }
    if (laps_.size() < kMaxLaps) laps_.push_back((uint32_t)((us - lastUs_) / 1000));
    lastUs_ = us;
    if (targetLaps && laps_.size() >= targetLaps) state_ = FINISHED;
  }

  State state() const { return state_; }
  const std::vector<uint32_t>& laps() const { return laps_; }

  // Total elapsed ms: live while running, frozen when finished.
  uint32_t elapsedMs(int64_t nowUs) const {
    if (state_ == ARMED) return 0;
    return (uint32_t)(((state_ == RUNNING ? nowUs : lastUs_) - startUs_) / 1000);
  }
  // Current (unfinished) lap ms.
  uint32_t currentLapMs(int64_t nowUs) const {
    return state_ == RUNNING ? (uint32_t)((nowUs - lastUs_) / 1000) : 0;
  }

 private:
  State state_ = ARMED;
  int64_t startUs_ = 0, lastUs_ = 0;
  std::vector<uint32_t> laps_;
};
