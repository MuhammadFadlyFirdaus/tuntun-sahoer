#pragma once
// Builds Indonesian phrases as sequences of clip names (files /audio/<name>.wav).
#include "ts_types.h"

namespace ts {

constexpr size_t kMaxClips = 8;

struct Phrase {
  const char* clips[kMaxClips] = {};
  size_t count = 0;
  void add(const char* clip);  // ignored when full
};

// Every clip name the firmware can ask for (no path, no extension).
extern const char* const kAllClips[];
extern const size_t kAllClipsCount;

Phrase announcePhrase(Label label, Position pos);               // {"orang","kiri"}
Phrase forceScanPhrase(const Detection* top, float distanceM);  // top null -> "tidak_ada"; distance < 0 -> "jarak_tidak_terbaca"
void appendDistance(Phrase& p, float distanceM);                // clamp 0..4.0, round half up to 0.1 m
Phrase singleClip(const char* clip);

}  // namespace ts
