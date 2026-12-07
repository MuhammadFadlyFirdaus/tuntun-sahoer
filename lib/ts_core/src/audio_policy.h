#pragma once
// Which sound may interrupt which, and when the ultrasonic side should request a sound.
#include "hazard.h"
#include "ts_types.h"

namespace ts {

// True if a request of kind `incoming` should stop what is `playing` and play instead.
bool shouldPreempt(PlayKind playing, PlayKind incoming);

enum class AlertAction : uint8_t { None, ObstacleBeep, FastBeep, DropOffSeq, SensorError };

struct AlertConfig {
  uint32_t fastRepeatMs = 300;
  uint32_t sensorErrorRepeatMs = 60000;
};

class AlertScheduler {
 public:
  explicit AlertScheduler(const AlertConfig& cfg = {}) : cfg_(cfg) {}
  // Call every ultrasonic cycle with the detector status.
  AlertAction update(const HazardStatus& s, uint32_t nowMs);

 private:
  AlertConfig cfg_;
  Hazard last_ = Hazard::None;
  uint32_t lastBeepMs_ = 0;
  bool failActive_ = false;
  uint32_t lastFailMs_ = 0;
};

}  // namespace ts
