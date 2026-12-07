#pragma once
// Speaker output: I2S to MAX98357, generated beeps and LittleFS voice clips.
#include "phrase.h"
#include "ts_types.h"

// Mounts LittleFS, installs I2S (port 1; port 0 belongs to the camera), starts the audio task on core 0.
// Returns false only if I2S cannot be started (missing clips are logged, beeps still work).
bool audioBegin();

// Non-blocking. Beep kinds ignore `phrase`; speech kinds copy it.
// What may interrupt what is decided by ts::shouldPreempt.
void audioRequest(ts::PlayKind kind, const ts::Phrase* phrase = nullptr);

ts::PlayKind audioNowPlaying();

// Text of the last speech / drop-off sequence started (e.g. "orang kiri"); beeps don't change it.
void audioLastPhrase(char* buf, size_t len);
