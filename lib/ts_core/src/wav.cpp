#include "wav.h"

#include <string.h>

namespace ts {

namespace {
uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
}  // namespace

bool parseWav(const uint8_t* buf, size_t len, WavInfo* out) {
  if (!buf || len < 12 || memcmp(buf, "RIFF", 4) != 0 || memcmp(buf + 8, "WAVE", 4) != 0) return false;
  bool haveFmt = false;
  uint16_t format = 0;
  WavInfo info{};
  size_t pos = 12;
  while (pos + 8 <= len) {
    const uint8_t* c = buf + pos;
    uint32_t size = rd32(c + 4);
    if (memcmp(c, "fmt ", 4) == 0) {
      if (size < 16 || pos + 8 + 16 > len) return false;
      format = rd16(c + 8);
      info.channels = rd16(c + 10);
      info.sampleRate = rd32(c + 12);
      info.bitsPerSample = rd16(c + 22);
      haveFmt = true;
    } else if (memcmp(c, "data", 4) == 0) {
      if (!haveFmt) return false;
      info.dataOffset = (uint32_t)(pos + 8);
      info.dataSize = size;
      if (format != 1 || info.sampleRate != 16000 || info.channels != 1 || info.bitsPerSample != 16) return false;
      *out = info;
      return true;
    }
    // Reject sizes that run past the buffer before advancing (32-bit size_t would wrap).
    if (size > len - pos - 8) return false;
    pos += 8 + (size_t)size + (size & 1);  // chunks are word aligned
  }
  return false;
}

}  // namespace ts
