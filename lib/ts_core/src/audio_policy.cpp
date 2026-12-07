#include "audio_policy.h"

namespace ts {

bool shouldPreempt(PlayKind playing, PlayKind incoming) {
  using K = PlayKind;
  if (incoming == K::Idle) return false;
  switch (playing) {
    case K::Idle: return true;
    case K::CameraSpeech: return incoming != K::CameraSpeech;
    case K::PrioritySpeech: return incoming == K::DropOffSeq || incoming == K::FastBeep;
    case K::ObstacleBeep: return incoming == K::DropOffSeq || incoming == K::FastBeep || incoming == K::PrioritySpeech;
    case K::DropOffSeq: return incoming == K::FastBeep;
    case K::FastBeep: return false;
  }
  return false;
}

AlertAction AlertScheduler::update(const HazardStatus& s, uint32_t nowMs) {
  AlertAction a = AlertAction::None;
  bool entered = s.hazard != last_;
  last_ = s.hazard;

  if (s.dropOffEvent) {
    a = AlertAction::DropOffSeq;
  } else if (s.hazard == Hazard::Fast) {
    if (entered || nowMs - lastBeepMs_ >= cfg_.fastRepeatMs) a = AlertAction::FastBeep;
  } else if (s.hazard == Hazard::Obstacle) {
    if (entered || nowMs - lastBeepMs_ >= obstacleBeepIntervalMs(s.distanceM)) a = AlertAction::ObstacleBeep;
  }
  if (a == AlertAction::FastBeep || a == AlertAction::ObstacleBeep) lastBeepMs_ = nowMs;

  if (!s.sensorFailed) {
    failActive_ = false;
  } else if (a == AlertAction::None && (!failActive_ || nowMs - lastFailMs_ >= cfg_.sensorErrorRepeatMs)) {
    failActive_ = true;
    lastFailMs_ = nowMs;
    a = AlertAction::SensorError;
  }
  return a;
}

}  // namespace ts
