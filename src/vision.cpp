#include "vision.h"

#include <Arduino.h>

#include "announce.h"
#include "audio.h"
#include "config.h"
#include "detector.h"
#include "phrase.h"
#include "shared_state.h"

namespace {

constexpr size_t kMaxDetections = 10;

volatile bool gPressed = false;
volatile uint32_t gPressMs = 0;

void IRAM_ATTR onButton() {
  gPressMs = millis();
  gPressed = true;
}

void visionTask(void*) {
  ts::AnnounceFilter filter(ts::AnnounceConfig{ANNOUNCE_MIN_CONF, ANNOUNCE_FRAMES, ANNOUNCE_COOLDOWN_MS});
  ts::Debouncer debouncer(BUTTON_LOCKOUT_MS);
  ts::Detection dets[kMaxDetections];

  for (;;) {
    bool force = false;
    if (gPressed) {
      gPressed = false;
      force = debouncer.onPress(gPressMs);
    }

    size_t n = 0;
    if (!detect(dets, kMaxDetections, &n)) n = 0;
    uint32_t now = millis();

    if (force) {
      ts::Detection top;
      bool found = pickForceScan(dets, n, FORCE_SCAN_MIN_CONF, &top);
      ts::Phrase p = ts::forceScanPhrase(found ? &top : nullptr, g_distanceM.load());
      audioRequest(ts::PlayKind::PrioritySpeech, &p);
      Serial.printf("force scan: %s\n", found ? p.clips[0] : "nothing");
    } else if (detectorHasModel()) {
      ts::Detection hit;
      bool say = filter.update(dets, n, now, &hit);
      if (say && (ts::Hazard)g_hazard.load() == ts::Hazard::None && audioNowPlaying() == ts::PlayKind::Idle) {
        ts::Phrase p = ts::announcePhrase(hit.label, ts::positionFromCx(hit.cx));
        audioRequest(ts::PlayKind::CameraSpeech, &p);
        Serial.printf("announce: %s %s (%.2f)\n", p.clips[0], p.clips[1], hit.confidence);
      }
    }

    if (!detectorHasModel()) vTaskDelay(pdMS_TO_TICKS(100));
  }
}

}  // namespace

void visionBegin() {
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_BUTTON), onButton, FALLING);
  xTaskCreatePinnedToCore(visionTask, "vision", 8192, nullptr, 2, nullptr, 1);
}
