#include <Arduino.h>

#include "config.h"

void setup() {
  Serial.begin(115200);  // TX only: GPIO3 (RX) is the button
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  Serial.println("Tuntun Sahoer boot");
}

void loop() { vTaskDelete(nullptr); }
