#pragma once
// Debug build only: the latest camera frame (JPEG) + the detections the model produced on it,
// handed from the vision task to the web server.
#include <freertos/FreeRTOS.h>

#include "telemetry.h"

bool frameShareBegin();  // allocates the PSRAM buffer and mutex
void framePublish(const uint8_t* jpg, size_t len, const ts::Detection* dets, size_t n, uint32_t inferMs);
// Waits up to `wait` for a frame newer than afterSeq; on success *jpg is a heap copy (caller frees with free()).
bool frameCopyLatest(uint32_t afterSeq, uint8_t** jpg, size_t* len, uint32_t* seq, TickType_t wait);
// Fills dets, nDets, inferMs, fps, frameSeq of t.
void frameDetections(ts::Telemetry& t);
