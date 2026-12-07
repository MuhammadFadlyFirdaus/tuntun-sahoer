#include "config.h"

#if TS_DEBUG_WEB

#include "frame_share.h"

#include <Arduino.h>
#include <freertos/semphr.h>
#include <string.h>

namespace {

constexpr size_t kMaxJpeg = 64 * 1024;  // QVGA JPEG q12 is typically 6-15 KB
constexpr size_t kFpsWindow = 10;

SemaphoreHandle_t gLock = nullptr;
uint8_t* gJpg = nullptr;
size_t gLen = 0;
uint32_t gSeq = 0;
ts::Detection gDets[ts::kMaxTelemetryDets];
size_t gN = 0;
uint32_t gInferMs = 0;
uint32_t gTimes[kFpsWindow] = {};
size_t gTimeIdx = 0;

}  // namespace

bool frameShareBegin() {
  gLock = xSemaphoreCreateMutex();
  gJpg = (uint8_t*)ps_malloc(kMaxJpeg);
  if (!gLock || !gJpg) {
    Serial.println("frame share: allocation failed (stream off)");
    return false;
  }
  return true;
}

void framePublish(const uint8_t* jpg, size_t len, const ts::Detection* dets, size_t n, uint32_t inferMs) {
  if (!gLock || !gJpg || len > kMaxJpeg) return;
  xSemaphoreTake(gLock, portMAX_DELAY);
  memcpy(gJpg, jpg, len);
  gLen = len;
  gN = n < ts::kMaxTelemetryDets ? n : ts::kMaxTelemetryDets;
  memcpy(gDets, dets, gN * sizeof(ts::Detection));
  gInferMs = inferMs;
  gSeq++;
  gTimes[gTimeIdx] = millis();
  gTimeIdx = (gTimeIdx + 1) % kFpsWindow;
  xSemaphoreGive(gLock);
}

bool frameCopyLatest(uint32_t afterSeq, uint8_t** jpg, size_t* len, uint32_t* seq, TickType_t wait) {
  if (!gLock) return false;
  TickType_t start = xTaskGetTickCount();
  for (;;) {
    xSemaphoreTake(gLock, portMAX_DELAY);
    if (gSeq > afterSeq && gLen > 0) {
      uint8_t* copy = (uint8_t*)ps_malloc(gLen);
      if (copy) {
        memcpy(copy, gJpg, gLen);
        *jpg = copy;
        *len = gLen;
        *seq = gSeq;
      }
      xSemaphoreGive(gLock);
      return copy != nullptr;
    }
    xSemaphoreGive(gLock);
    if (xTaskGetTickCount() - start >= wait) return false;
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

void frameDetections(ts::Telemetry& t) {
  if (!gLock) return;
  xSemaphoreTake(gLock, portMAX_DELAY);
  t.nDets = gN;
  memcpy(t.dets, gDets, gN * sizeof(ts::Detection));
  t.inferMs = gInferMs;
  t.frameSeq = gSeq;
  // fps over the frames in the window
  size_t count = gSeq < kFpsWindow ? gSeq : kFpsWindow;
  float fps = 0;
  if (count >= 2) {
    uint32_t newest = gTimes[(gTimeIdx + kFpsWindow - 1) % kFpsWindow];
    uint32_t oldest = gTimes[(gTimeIdx + kFpsWindow - count) % kFpsWindow];
    if (newest > oldest && millis() - newest < 2000) fps = (count - 1) * 1000.0f / (newest - oldest);
  }
  t.fps = fps;
  xSemaphoreGive(gLock);
}

#endif
