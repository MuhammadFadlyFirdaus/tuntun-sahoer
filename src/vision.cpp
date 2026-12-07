#include "vision.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_timer.h>

#include "announce.h"
#include "audio.h"
#include "camera.h"
#include "config.h"
#include "detector.h"
#include "frame_share.h"
#include "phrase.h"
#include "shared_state.h"
#include "telemetry.h"

namespace {

constexpr size_t kMaxDetections = 10;

volatile bool gPressed = false;
volatile uint32_t gPressMs = 0;

void IRAM_ATTR onButton(void*) {
  gPressMs = (uint32_t)(esp_timer_get_time() / 1000);  // millis() is not in IRAM in this core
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
      if (force) g_buttonMs.store(gPressMs);
    }

    size_t n = 0;
    uint32_t inferMs = 0;
    bool wantFrame = detectorHasModel() || (TS_DEBUG_WEB && cameraReady());
    camera_fb_t* fb = wantFrame ? cameraGrab() : nullptr;
    if (fb) {
      if (!detectFrame(fb, dets, kMaxDetections, &n, &inferMs)) n = 0;
#if TS_DEBUG_WEB
      framePublish(fb->buf, fb->len, dets, n, inferMs);
#endif
      cameraRelease(fb);
    }
    uint32_t now = millis();

    if (force) {
      ts::Detection top;
      bool found = pickForceScan(dets, n, FORCE_SCAN_MIN_CONF, &top);
      ts::Phrase p = ts::forceScanPhrase(found ? &top : nullptr, g_distanceM.load());
      audioRequest(ts::PlayKind::PrioritySpeech, &p);
      Serial.printf("force scan: %s (%.2f)\n", found ? ts::labelName(top.label) : "nothing", found ? top.confidence : 0.0f);
    } else if (detectorHasModel()) {
      ts::Detection hit;
      bool say = filter.update(dets, n, now, &hit);
      if (say && (ts::Hazard)g_hazard.load() == ts::Hazard::None && audioNowPlaying() == ts::PlayKind::Idle) {
        ts::Phrase p = ts::announcePhrase(hit.label);
        audioRequest(ts::PlayKind::CameraSpeech, &p);
        Serial.printf("announce: %s (%.2f)\n", ts::labelName(hit.label), hit.confidence);
      }
    }

    if (!detectorHasModel()) vTaskDelay(pdMS_TO_TICKS(100));
  }
}

}  // namespace

void visionBegin() {
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  gpio_set_intr_type((gpio_num_t)PIN_BUTTON, GPIO_INTR_NEGEDGE);
  gpio_isr_handler_add((gpio_num_t)PIN_BUTTON, onButton, nullptr);
  xTaskCreatePinnedToCore(visionTask, "vision", 8192, nullptr, 2, nullptr, 1);
}
