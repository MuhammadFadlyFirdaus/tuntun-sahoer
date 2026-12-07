#pragma once
// Debug build only: the latest camera frame (JPEG) + the detections the model produced on it,
// handed from the vision task to the web server.
#include <freertos/FreeRTOS.h>

#include "telemetry.h"

bool frameShareBegin();  // allocates the PSRAM buffer and mutex
void framePublish(const uint8_t* jpg, size_t len, const ts::Detection* dets, size_t n, uint32_t inferMs);
// Waits up to `wait` for a frame newer than afterSeq and copies it into dst (capacity cap).
bool frameCopyLatest(uint32_t afterSeq, uint8_t* dst, size_t cap, size_t* len, uint32_t* seq, TickType_t wait);
constexpr size_t kFrameMaxJpeg = 64 * 1024;  // QVGA JPEG q12 is typically 6-15 KB
// Fills dets, nDets, inferMs, fps, frameSeq of t.
void frameDetections(ts::Telemetry& t);
