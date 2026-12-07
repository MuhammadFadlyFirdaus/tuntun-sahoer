#pragma once
// Shared types for Tuntun Sahoer core logic. No Arduino/ESP-IDF headers here.
#include <stddef.h>
#include <stdint.h>

namespace ts {

enum class Label : uint8_t { Tangga, Orang, Obstacle, Count };
enum class Position : uint8_t { Kiri, Depan, Kanan };

struct Detection {
  Label label;
  float confidence;
  float cx;  // horizontal centre of the box, 0 (left) .. 1 (right)
  // Box, normalised 0..1 of the model input (for the debug overlay).
  float x = 0, y = 0, w = 0, h = 0;
};

enum class Hazard : uint8_t { None, Obstacle, DropOff, Fast };

enum class PlayKind : uint8_t { Idle, CameraSpeech, PrioritySpeech, ObstacleBeep, DropOffSeq, FastBeep };

}  // namespace ts
