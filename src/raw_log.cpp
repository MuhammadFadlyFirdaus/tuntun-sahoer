#include "config.h"

#if TS_DEBUG_WEB

#include "raw_log.h"

#include <Arduino.h>

namespace {
constexpr size_t kCap = 512;  // ~20 s at 40 ms
RawSample* gBuf = nullptr;
uint32_t gNext = 1;
portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
}  // namespace

void rawLogBegin() { gBuf = (RawSample*)ps_calloc(kCap, sizeof(RawSample)); }

void rawLogAdd(const RawSample& s) {
  if (!gBuf) return;
  portENTER_CRITICAL(&gMux);
  RawSample& d = gBuf[gNext % kCap];
  d = s;
  d.idx = gNext++;
  portEXIT_CRITICAL(&gMux);
}

size_t rawLogSince(uint32_t after, RawSample* out, size_t max) {
  if (!gBuf) return 0;
  size_t n = 0;
  portENTER_CRITICAL(&gMux);
  uint32_t first = gNext > kCap ? gNext - kCap : 1;
  if (after + 1 > first) first = after + 1;
  for (uint32_t i = first; i < gNext && n < max; i++) out[n++] = gBuf[i % kCap];
  portEXIT_CRITICAL(&gMux);
  return n;
}

#else

#include "raw_log.h"
void rawLogBegin() {}
void rawLogAdd(const RawSample&) {}
size_t rawLogSince(uint32_t, RawSample*, size_t) { return 0; }

#endif
