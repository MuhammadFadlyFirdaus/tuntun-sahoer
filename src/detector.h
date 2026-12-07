#pragma once
// Model. detector_ei.cpp is used when the Edge Impulse library
// (lib/tuntun-sahoer_inferencing/) is present, detector_stub.cpp otherwise.
#include <esp_camera.h>

#include "ts_types.h"

bool detectorBegin();  // EI: starts the camera + buffers. Stub: always true.
bool detectorHasModel();
// Runs inference on a JPEG QVGA frame. Fills up to `max` detections (with boxes) and the inference time.
// Stub: *n = 0.
bool detectFrame(camera_fb_t* fb, ts::Detection* out, size_t max, size_t* n, uint32_t* inferMs);
