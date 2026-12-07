#include <Arduino.h>

#include "audio.h"
#include "config.h"
#include "shared_state.h"
#include "ultrasonic.h"
#include "vision.h"
#include "detector.h"

std::atomic<float> g_distanceM{-1.0f};
std::atomic<uint8_t> g_hazard{0};

void setup() {
  Serial.begin(115200);               // TX only
  pinMode(PIN_BUTTON, INPUT_PULLUP);  // GPIO3 (U0R) becomes the button
  Serial.println("Tuntun Sahoer boot");

  if (!audioBegin()) Serial.println("audio init failed");
  ultrasonicBegin();  // says "siap" once the floor distance is learned
  if (!detectorBegin()) Serial.println("detector init failed: camera announcements off");
  visionBegin();
}

void loop() { vTaskDelete(nullptr); }
