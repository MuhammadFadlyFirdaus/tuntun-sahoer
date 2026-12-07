#pragma once
// Debug telemetry snapshot and its JSON encoding for the web debugger (/status).
#include "phrase.h"
#include "ts_types.h"

namespace ts {

constexpr size_t kMaxTelemetryDets = 10;

struct Telemetry {
  uint32_t t;            // ms uptime
  float dist;            // m, < 0 = no echo
  float floor;           // m
  float speed;           // m/s closing
  Hazard hazard;
  bool baseline;
  bool sensorFail;
  PlayKind playing;
  char lastPhrase[64];
  uint32_t buttonMs;     // ms of last accepted press, 0 = never
  bool model;
  uint32_t inferMs;
  float fps;
  uint32_t frameSeq;
  Detection dets[kMaxTelemetryDets];
  size_t nDets;
  uint32_t heap;
  uint32_t psram;
  uint8_t clients;
  uint32_t loopMs;       // max ultrasonic cycle over the last second
  const char* reset;     // reset reason name
};

// Writes the /status JSON into buf. Returns bytes written (excluding NUL), or 0 if it does not fit.
size_t buildStatusJson(const Telemetry& t, char* buf, size_t len);

const char* labelName(Label l);         // human | stairs_up | stairs_down | clear
const char* hazardName(Hazard h);       // none | obstacle | dropoff | fast
const char* playKindName(PlayKind k);   // idle | camera | priority | obstacle | dropoff | fast

// Clip names joined by spaces; truncated at a word boundary to fit.
void phraseToText(const Phrase& p, char* buf, size_t len);

}  // namespace ts
