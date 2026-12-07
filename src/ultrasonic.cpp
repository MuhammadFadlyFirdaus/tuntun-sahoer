#include "ultrasonic.h"

#include <Arduino.h>

#include "audio.h"
#include "audio_policy.h"
#include "config.h"
#include "hazard.h"
#include "phrase.h"
#include "shared_state.h"

namespace {

const char* hazardName(ts::Hazard h) {
  switch (h) {
    case ts::Hazard::Obstacle: return "obstacle";
    case ts::Hazard::DropOff: return "drop-off";
    case ts::Hazard::Fast: return "FAST";
    default: return "-";
  }
}

void ultrasonicTask(void*) {
  ts::HazardDetector detector(kHazardCfg);
  ts::AlertScheduler scheduler(kAlertCfg);
  bool saidReady = false;
  uint32_t lastLog = 0;
  TickType_t wake = xTaskGetTickCount();

  for (;;) {
    float raw = ultrasonicReadM();
    uint32_t now = millis();
    ts::HazardStatus s = detector.update(raw, now);
    g_distanceM.store(s.distanceM);
    g_hazard.store((uint8_t)s.hazard);

    if (!saidReady && s.baselineReady) {
      saidReady = true;
      ts::Phrase p = ts::singleClip("siap");
      audioRequest(ts::PlayKind::PrioritySpeech, &p);
      Serial.printf("floor baseline %.2f m\n", s.floorM);
    }

    switch (scheduler.update(s, now)) {
      case ts::AlertAction::ObstacleBeep: audioRequest(ts::PlayKind::ObstacleBeep); break;
      case ts::AlertAction::FastBeep: audioRequest(ts::PlayKind::FastBeep); break;
      case ts::AlertAction::DropOffSeq: audioRequest(ts::PlayKind::DropOffSeq); break;
      case ts::AlertAction::SensorError: {
        ts::Phrase p = ts::singleClip("sensor_error");
        audioRequest(ts::PlayKind::PrioritySpeech, &p);
        break;
      }
      case ts::AlertAction::None: break;
    }

    if (now - lastLog >= ULTRASONIC_LOG_MS) {
      lastLog = now;
      Serial.printf("dist %.2f m  floor %.2f  %s%s\n", s.distanceM, s.floorM, hazardName(s.hazard),
                    s.sensorFailed ? "  SENSOR FAIL" : "");
    }
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(ULTRASONIC_PERIOD_MS));
  }
}

}  // namespace

float ultrasonicReadM() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  unsigned long us = pulseIn(PIN_ECHO, HIGH, ECHO_TIMEOUT_US);
  if (us == 0) return -1.0f;
  return us * 0.000343f / 2.0f;
}

void ultrasonicBegin() {
  pinMode(PIN_TRIG, OUTPUT);
  digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT);
  xTaskCreatePinnedToCore(ultrasonicTask, "ultrasonic", 4096, nullptr, 5, nullptr, 0);
}
