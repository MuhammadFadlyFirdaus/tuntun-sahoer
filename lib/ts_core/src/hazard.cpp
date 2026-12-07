#include "hazard.h"

#include <math.h>

namespace ts {

namespace {

void sortFloats(float* a, size_t n) {
  for (size_t i = 1; i < n; i++) {
    float v = a[i];
    size_t j = i;
    while (j > 0 && a[j - 1] > v) {
      a[j] = a[j - 1];
      j--;
    }
    a[j] = v;
  }
}

}  // namespace

HazardDetector::HazardDetector(const HazardConfig& cfg) : cfg_(cfg), floor_(cfg.defaultFloorM) {}

float HazardDetector::filter(float rawM) {
  raw_[0] = raw_[1];
  raw_[1] = raw_[2];
  raw_[2] = rawM < 0 ? INFINITY : rawM;
  if (rawCount_ < 3) rawCount_++;
  float m;
  if (rawCount_ < 3) {
    m = raw_[2];
  } else {
    float s[3] = {raw_[0], raw_[1], raw_[2]};
    sortFloats(s, 3);
    m = s[1];
  }
  return isinf(m) ? -1.0f : m;
}

float HazardDetector::speed(float d, uint32_t nowMs) {
  float v = 0.0f;
  if (filtCount_ >= 2 && d >= 0 && prevFilt_[0] >= 0 && nowMs > prevT_[0]) {
    v = (prevFilt_[0] - d) / ((nowMs - prevT_[0]) / 1000.0f);
  }
  prevFilt_[0] = prevFilt_[1];
  prevT_[0] = prevT_[1];
  prevFilt_[1] = d;
  prevT_[1] = nowMs;
  if (filtCount_ < 2) filtCount_++;
  return v;
}

void HazardDetector::learn(float rawM, uint32_t nowMs) {
  if (rawM >= 0) {
    learnD_[learnHead_] = rawM;
    learnT_[learnHead_] = nowMs;
    learnHead_ = (learnHead_ + 1) % kLearnMax;
    if (learnN_ < kLearnMax) learnN_++;
  }
  uint32_t elapsed = nowMs - startMs_;
  if (elapsed >= cfg_.baselineWindowMs) {
    float recent[kLearnMax];
    size_t n = 0;
    for (size_t i = 0; i < learnN_; i++) {
      if (nowMs - learnT_[i] <= cfg_.baselineWindowMs) recent[n++] = learnD_[i];
    }
    if (n >= 5) {
      sortFloats(recent, n);
      float med = recent[n / 2];
      if (med >= cfg_.baselineMinM && med <= cfg_.baselineMaxM) {
        floor_ = med;
        ready_ = true;
        return;
      }
    }
  }
  if (elapsed >= cfg_.baselineTimeoutMs) {
    floor_ = cfg_.defaultFloorM;
    ready_ = true;
  }
}

void HazardDetector::relearn(float d, uint32_t nowMs) {
  float minFloor = cfg_.obstacleM > cfg_.baselineMinM ? cfg_.obstacleM : cfg_.baselineMinM;
  bool plausible = d >= minFloor && d <= cfg_.baselineMaxM && fabsf(d - floor_) > cfg_.bandM;
  if (!plausible) {
    candActive_ = false;
    return;
  }
  if (!candActive_ || fabsf(d - cand_) > cfg_.bandM) {
    candActive_ = true;
    cand_ = d;
    candSince_ = nowMs;
  } else if (nowMs - candSince_ >= cfg_.relearnMs) {
    floor_ = d;
    candActive_ = false;
  }
}

HazardStatus HazardDetector::update(float rawM, uint32_t nowMs) {
  if (!started_) {
    started_ = true;
    startMs_ = nowMs;
  }

  if (rawM < 0) {
    if (!noEcho_) {
      noEcho_ = true;
      noEchoSince_ = nowMs;
    }
  } else {
    noEcho_ = false;
  }
  uint32_t noEchoMs = noEcho_ ? nowMs - noEchoSince_ : 0;

  float d = filter(rawM);
  float v = speed(d, nowMs);

  if (!ready_) learn(rawM, nowMs);
  if (ready_) relearn(d, nowMs);
  float floorM = ready_ ? floor_ : cfg_.defaultFloorM;

  bool fast = d >= 0 && d < cfg_.fastMaxM && v > cfg_.fastSpeedMps;
  bool drop = ready_ && ((d >= 0 && d > floorM + cfg_.bandM) ||
                         (d < 0 && noEcho_ && noEchoMs >= cfg_.dropNoEchoMs));
  bool obstacle = d >= 0 && d < floorM - cfg_.bandM && d < cfg_.obstacleM;

  HazardStatus s{};
  s.hazard = fast ? Hazard::Fast : drop ? Hazard::DropOff : obstacle ? Hazard::Obstacle : Hazard::None;
  s.distanceM = d;
  s.speedMps = v;

  bool inBand = d >= 0 && fabsf(d - floorM) <= cfg_.bandM;
  if (s.hazard == Hazard::DropOff && dropArmed_) {
    s.dropOffEvent = true;
    dropArmed_ = false;
  }
  if (inBand) dropArmed_ = true;

  if (ready_ && s.hazard == Hazard::None && inBand) {
    floor_ += cfg_.trackAlpha * (d - floor_);
    floorM = floor_;
  }

  s.sensorFailed = noEcho_ && noEchoMs >= cfg_.sensorFailMs;
  s.baselineReady = ready_;
  s.floorM = floorM;
  return s;
}

float echoUsToMeters(uint32_t us) { return us == 0 ? -1.0f : us * 0.000343f / 2.0f; }

uint32_t obstacleBeepIntervalMs(float distanceM) {
  float d = distanceM < 0.3f ? 0.3f : distanceM > 1.5f ? 1.5f : distanceM;
  return (uint32_t)lroundf(100.0f + (d - 0.3f) / 1.2f * 500.0f);
}

}  // namespace ts
