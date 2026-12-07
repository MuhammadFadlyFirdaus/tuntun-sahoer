#pragma once
// Minimal WAV header parser for 16 kHz mono 16-bit PCM clips.
#include "ts_types.h"

namespace ts {

struct WavInfo {
  uint32_t sampleRate;
  uint16_t channels;
  uint16_t bitsPerSample;
  uint32_t dataOffset;  // byte offset of the first sample from the file start
  uint32_t dataSize;    // bytes of sample data, as declared in the header
};

// buf holds the start of the file (header region; sample data need not be included).
// Walks RIFF chunks, so extra chunks (FLLR, LIST, ...) before "data" are skipped.
// Returns true only for PCM, 16000 Hz, mono, 16-bit.
bool parseWav(const uint8_t* buf, size_t len, WavInfo* out);

}  // namespace ts
