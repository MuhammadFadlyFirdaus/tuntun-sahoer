#include <Arduino.h>

#include "audio.h"
#include "config.h"
#include "shared_state.h"

std::atomic<float> g_distanceM{-1.0f};
std::atomic<uint8_t> g_hazard{0};

void setup() {
  Serial.begin(115200);               // TX only
  pinMode(PIN_BUTTON, INPUT_PULLUP);  // GPIO3 (U0R) becomes the button
  Serial.println("Tuntun Sahoer boot");

  if (!audioBegin()) Serial.println("audio init failed");
  ts::Phrase siap = ts::singleClip("siap");
  audioRequest(ts::PlayKind::PrioritySpeech, &siap);
}

void loop() { vTaskDelete(nullptr); }
