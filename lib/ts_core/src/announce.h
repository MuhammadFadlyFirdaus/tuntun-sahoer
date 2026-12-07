#pragma once
// Camera announcement rules, force-scan choice, button debounce.
#include "ts_types.h"

namespace ts {

struct AnnounceConfig {
  float minConf = 0.7f;
  uint8_t framesNeeded = 3;
  uint32_t cooldownMs = 5000;
};

class AnnounceFilter {
 public:
  explicit AnnounceFilter(const AnnounceConfig& cfg = {});
  // Call once per inference frame with the class probabilities. Returns true and fills *out
  // when a class should be spoken: >= minConf on framesNeeded consecutive frames, not in
  // cooldown, highest priority first. Clear is never announced.
  bool update(const Detection* dets, size_t n, uint32_t nowMs, Detection* out);

 private:
  static const size_t kLabels = (size_t)Label::Count;
  AnnounceConfig cfg_;
  uint8_t streak_[kLabels] = {};
  bool announced_[kLabels] = {};
  uint32_t lastMs_[kLabels] = {};
};

// Highest-probability class with probability >= minConf (may be Clear).
bool pickForceScan(const Detection* dets, size_t n, float minConf, Detection* out);

class Debouncer {
 public:
  explicit Debouncer(uint32_t lockoutMs = 400) : lockoutMs_(lockoutMs) {}
  // True if the press is accepted (first press, or >= lockoutMs after the last accepted one).
  bool onPress(uint32_t nowMs);

 private:
  uint32_t lockoutMs_;
  bool any_ = false;
  uint32_t lastMs_ = 0;
};

}  // namespace ts
