// Used until the Edge Impulse Arduino library is dropped into lib/.
#if !__has_include(<tuntun-sahoer_inferencing.h>)

#include <Arduino.h>

#include "detector.h"

bool detectorBegin() {
  Serial.println("no model installed: camera announcements off (ultrasonic + button still work)");
  return true;
}

bool detectorHasModel() { return false; }

bool detect(ts::Detection*, size_t, size_t* n) {
  *n = 0;
  return true;
}

#endif
