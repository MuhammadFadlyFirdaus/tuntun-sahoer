#include "phrase.h"

#include <math.h>

#include "announce.h"

namespace ts {

namespace {
const char* const kDigits[10] = {"n0", "n1", "n2", "n3", "n4", "n5", "n6", "n7", "n8", "n9"};

const char* labelClip(Label l) {
  switch (l) {
    case Label::Tangga: return "tangga";
    case Label::Orang: return "orang";
    default: return "halangan";
  }
}

const char* positionClip(Position p) {
  switch (p) {
    case Position::Kiri: return "kiri";
    case Position::Kanan: return "kanan";
    default: return "depan";
  }
}
}  // namespace

const char* const kAllClips[] = {
    "orang", "tangga", "halangan", "kiri", "kanan", "depan", "awas", "turunan", "tidak_ada",
    "n0", "n1", "n2", "n3", "n4", "n5", "n6", "n7", "n8", "n9",
    "koma", "meter", "jarak_tidak_terbaca", "sensor_error", "siap",
};
const size_t kAllClipsCount = sizeof(kAllClips) / sizeof(kAllClips[0]);

void Phrase::add(const char* clip) {
  if (count < kMaxClips) clips[count++] = clip;
}

Phrase announcePhrase(Label label, Position pos) {
  Phrase p;
  p.add(labelClip(label));
  p.add(positionClip(pos));
  return p;
}

void appendDistance(Phrase& p, float distanceM) {
  float d = distanceM < 0.0f ? 0.0f : distanceM > 4.0f ? 4.0f : distanceM;
  int tenths = (int)floorf(d * 10.0f + 0.5f);
  if (tenths > 40) tenths = 40;
  p.add(kDigits[tenths / 10]);
  p.add("koma");
  p.add(kDigits[tenths % 10]);
  p.add("meter");
}

Phrase forceScanPhrase(const Detection* top, float distanceM) {
  Phrase p;
  if (top) {
    p = announcePhrase(top->label, positionFromCx(top->cx));
  } else {
    p.add("tidak_ada");
  }
  if (distanceM < 0) {
    p.add("jarak_tidak_terbaca");
  } else {
    appendDistance(p, distanceM);
  }
  return p;
}

Phrase singleClip(const char* clip) {
  Phrase p;
  p.add(clip);
  return p;
}

}  // namespace ts
