#pragma once
// Camera + model. detector_ei.cpp is used when the Edge Impulse library
// (lib/tuntun-sahoer_inferencing/) is present, detector_stub.cpp otherwise.
#include "ts_types.h"

bool detectorBegin();     // EI: initialises the camera. Stub: always true.
bool detectorHasModel();
// Runs one capture + inference. Fills up to `max` detections. Stub: *n = 0.
bool detect(ts::Detection* out, size_t max, size_t* n);
