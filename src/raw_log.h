#pragma once
// Debug build only: per-cycle raw ultrasonic record, read by the web debugger's recorder.
#include <stddef.h>
#include <stdint.h>

struct RawSample {
  uint32_t idx;      // running sample number
  uint32_t t;        // ms
  uint32_t widthUs;  // measured echo width, 0 = no echo
  uint8_t edges;     // GPIO edges seen on ECHO during the cycle (2 = clean pulse)
  uint8_t rises;     // rising edges seen while waiting (1 = clean)
  int16_t rawCm;     // raw reading in cm, -1 = no echo
  int16_t filtCm;    // filtered distance in cm, -1 = no echo
  int16_t floorCm;
  int16_t speedCms;  // closing speed cm/s
  uint8_t hazard;    // ts::Hazard
  uint8_t playing;   // ts::PlayKind
};

void rawLogBegin();
void rawLogAdd(const RawSample& s);  // fills s.idx
// Copies samples with idx > after into out (oldest first), up to max. Returns count.
size_t rawLogSince(uint32_t after, RawSample* out, size_t max);
