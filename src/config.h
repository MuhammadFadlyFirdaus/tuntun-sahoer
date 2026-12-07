#pragma once
// All pins and tuning values in one place. Values from tuntun-sahoer.md and the design doc.
#include <stdint.h>

#include "audio_policy.h"
#include "hazard.h"

// ---- Debug web UI (only in `pio run -e esp32cam-debug`) ----
#ifndef TS_DEBUG_WEB
#define TS_DEBUG_WEB 0
#endif
#define DEBUG_AP_SSID "TuntunSahoer-debug"
#define DEBUG_AP_PASS "tuntun123"
#define DEBUG_AP_CHANNEL 1
#define DEBUG_AP_MAX_CLIENTS 2

// ---- Pins (AI-Thinker ESP32-CAM) ----
#define PIN_TRIG 2
#define PIN_ECHO 12        // through 4.7k / 9.4k divider
#define PIN_BUTTON 3       // U0R, INPUT_PULLUP, button to GND
#define PIN_I2S_BCLK 14
#define PIN_I2S_LRC 15
#define PIN_I2S_DIN 13

// ---- Audio ----
#define AUDIO_SAMPLE_RATE 16000
#define BEEP_VOLUME 0.6f   // 0..1 software scale for generated beeps
#define VOICE_VOLUME 1.0f  // 0..1 software scale for voice clips (clips are pre-normalised by tools/process_voice.py)

#define BEEP_OBSTACLE_HZ 1000
#define BEEP_OBSTACLE_MS 60
#define BEEP_FAST_HZ 2000
#define BEEP_FAST_COUNT 3
#define BEEP_FAST_MS 50
#define BEEP_FAST_GAP_MS 40
#define BEEP_FAST_REPEAT_MS 300
#define BEEP_DROP_HZ_1 600
#define BEEP_DROP_HZ_2 400
#define BEEP_DROP_MS 150
#define BEEP_MISSING_CLIP_HZ 300  // played when a priority message clip is missing
#define BEEP_MISSING_CLIP_MS 120

// ---- Ultrasonic ----
// Mount the sensor chest-high, tilted 35-40 degrees DOWN so the floor reads ~2 m ahead.
#define ULTRASONIC_PERIOD_MS 40
#define ECHO_TIMEOUT_US 25000  // ~4 m
#define SENSOR_ERROR_REPEAT_MS 60000
#define ULTRASONIC_LOG_MS 500
// Thresholds: obstacle 1.5 m, fast 2.5 m/s within 2 m, floor band +/-0.25 m, see hazard.h defaults.
inline const ts::HazardConfig kHazardCfg{};
inline const ts::AlertConfig kAlertCfg{BEEP_FAST_REPEAT_MS, SENSOR_ERROR_REPEAT_MS};

// ---- Vision / button ----
#define ANNOUNCE_MIN_CONF 0.7f
#define ANNOUNCE_FRAMES 3
#define ANNOUNCE_COOLDOWN_MS 5000
#define FORCE_SCAN_MIN_CONF 0.5f
#define BUTTON_LOCKOUT_MS 400
