#pragma once
// State shared between tasks (written by the ultrasonic task, read by vision).
#include <atomic>
#include <stdint.h>

extern std::atomic<float> g_distanceM;  // filtered distance in metres, < 0 = no echo
extern std::atomic<uint8_t> g_hazard;   // ts::Hazard as uint8_t
