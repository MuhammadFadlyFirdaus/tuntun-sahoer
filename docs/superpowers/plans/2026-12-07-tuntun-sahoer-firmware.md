# Tuntun Sahoer Firmware Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** PlatformIO firmware for an AI-Thinker ESP32-CAM that beeps on ultrasonic hazards and announces people/stairs/obstacles in Indonesian from an Edge Impulse FOMO model, fully offline.

**Architecture:** All decision logic (filtering, hazard state, announcement rules, phrases, WAV parsing, audio interrupt rules, alert cadence, debounce) lives in an Arduino-free library `lib/ts_core` tested on the host with `pio test -e native`. Thin hardware glue in `src/` runs three FreeRTOS tasks: ultrasonic (core 0), audio (core 0), vision (core 1). The detector compiles against the Edge Impulse library when it is present in `lib/`, otherwise a stub.

**Tech Stack:** PlatformIO, `espressif32@6.9.0` (Arduino-ESP32 2.0.17), esp32-camera (bundled), legacy `driver/i2s.h`, LittleFS, Unity, macOS `say`/`afconvert`.

**Spec:** `docs/superpowers/specs/2026-12-07-tuntun-sahoer-firmware-design.md` (hardware: `tuntun-sahoer.md`)

## Global Constraints

- Pins: TRIG GPIO2, ECHO GPIO12, button GPIO3 `INPUT_PULLUP`, I2S BCLK 14 / LRC 15 / DIN 13.
- Serial is TX-only; GPIO3 reconfigured to `INPUT_PULLUP` after `Serial.begin(115200)`.
- Audio: 16 kHz, mono, 16-bit PCM; clips at `/audio/<name>.wav` in LittleFS.
- Tuning values (all in `src/config.h`): ultrasonic period 40 ms; obstacle < 1.5 m; fast object closing > 2.5 m/s and < 2.0 m; floor band ±0.25 m; drop-off no-echo ≥ 200 ms; baseline window 2000 ms, accepted range 1.0–3.5 m, fallback 2.0 m at 5000 ms; sensor failure after 10 000 ms no-echo, repeat every 60 000 ms; announce conf ≥ 0.7, 3 consecutive frames, 5000 ms cooldown; force scan conf ≥ 0.5; button lockout 400 ms; obstacle beep interval 100 ms @ 0.3 m → 600 ms @ 1.5 m.
- Label priority `tangga` > `orang` > `obstacle`. Position: cx < 0.33 kiri, cx > 0.67 kanan, else depan.
- `lib/ts_core` must not include any Arduino/ESP-IDF header.
- Edge Impulse header name: `tuntun-sahoer_inferencing.h`.

## Review Focus

1. **Clips missing from LittleFS** (user forgot `uploadfs`) → playback logs the missing name and skips it; beeps still work. Pinned by Task 7 Step 4 manual check.
2. **afconvert WAVs carry extra chunks** (`FLLR`, `LIST`) before `data` → parser walks chunks. Pinned by `test_wav_skips_unknown_chunks` (Task 5).
3. **Out-of-range or rounding distances** (0.04 m, 1.25 m, 4.37 m, no echo) → phrase clamps to 0.0–4.0, rounds half up. Pinned in Task 4.
4. **Single spurious reading while walking** (one no-echo or one 0.5 m spike on floor) → no alarm. Pinned by `test_single_spike_ignored` (Task 2).
5. **Powered on facing a wall or a person** → baseline outside 1.0–3.5 m rejected, fallback 2.0 m. Pinned by `test_baseline_rejects_wall_at_boot` (Task 2).

---

## File Map

```
platformio.ini, partitions.csv, .gitignore
lib/ts_core/src/
  ts_types.h        Label, Position, Detection, Hazard, PlayKind
  hazard.h/.cpp     HazardDetector, HazardConfig, HazardStatus, obstacleBeepIntervalMs
  announce.h/.cpp   AnnounceFilter, pickForceScan, positionFromCx, Debouncer
  phrase.h/.cpp     Phrase, announcePhrase, forceScanPhrase, appendDistance, kAllClips
  wav.h/.cpp        WavInfo, parseWav
  audio_policy.h/.cpp  shouldPreempt, AlertScheduler, AlertAction
test/test_hazard/ test_announce/ test_phrase/ test_audio_logic/   (test_main.cpp each)
src/
  config.h          pins + all tuning values + ts_core config instances
  shared_state.h    std::atomic<float> g_distanceM; std::atomic<uint8_t> g_hazard
  main.cpp          setup: serial, button ISR, audioBegin, tasks; loop deletes itself
  audio.h/.cpp      I2S, tone synth, WAV playback, audio task
  ultrasonic.h/.cpp sensor read + ultrasonic task
  detector.h        Detector API
  detector_stub.cpp / detector_ei.cpp (+ camera_pins.h)
  vision.h/.cpp     vision task + force scan
tools/make_voice.sh
data/audio/*.wav    24 clips
README.md
```

---

### Task 1: Scaffold project, toolchain check

**Files:**
- Create: `platformio.ini`, `partitions.csv`, `src/config.h`, `src/main.cpp`, `lib/ts_core/src/ts_types.h`, `test/test_hazard/test_main.cpp` (smoke only)
- Modify: `.gitignore` (already has `.pio/`)

**Interfaces:**
- Produces (`ts_types.h`, namespace `ts`):
  - `enum class Label : uint8_t { Tangga, Orang, Obstacle, Count };`
  - `enum class Position : uint8_t { Kiri, Depan, Kanan };`
  - `struct Detection { Label label; float confidence; float cx; };` (cx 0..1)
  - `enum class Hazard : uint8_t { None, Obstacle, DropOff, Fast };`
  - `enum class PlayKind : uint8_t { Idle, CameraSpeech, PrioritySpeech, ObstacleBeep, DropOffSeq, FastBeep };`
- Produces (`config.h`): `PIN_TRIG 2, PIN_ECHO 12, PIN_BUTTON 3, PIN_I2S_BCLK 14, PIN_I2S_LRC 15, PIN_I2S_DIN 13`, `AUDIO_SAMPLE_RATE 16000`, `AUDIO_VOLUME 0.6f`, `ULTRASONIC_PERIOD_MS 40`, `ECHO_TIMEOUT_US 25000`, beep tones (obstacle 1000 Hz/60 ms, fast 2000 Hz ×3 ×50 ms gap 40 ms every 300 ms, drop-off 600 Hz 150 ms + 400 Hz 150 ms), and every value from Global Constraints. ts_core config structs are added to this file by the tasks that define them.

- [ ] **Step 1: Write `platformio.ini`**

```ini
[platformio]
default_envs = esp32cam

[env:esp32cam]
platform = espressif32@6.9.0
board = esp32cam
framework = arduino
board_build.partitions = partitions.csv
board_build.filesystem = littlefs
monitor_speed = 115200
upload_speed = 460800
build_flags = -DBOARD_HAS_PSRAM -mfix-esp32-psram-cache-issue -DCORE_DEBUG_LEVEL=1
test_ignore = *

[env:native]
platform = native
build_flags = -std=gnu++17 -Wall -Wextra
test_build_src = no
```

- [ ] **Step 2: Write `partitions.csv`** (4 MB, no OTA; LittleFS uses label `spiffs`, Arduino's default)

```
# Name,   Type, SubType, Offset,   Size
nvs,      data, nvs,     0x9000,   0x5000
phy_init, data, phy,     0xe000,   0x1000
factory,  app,  factory, 0x10000,  0x2D0000
spiffs,   data, spiffs,  0x2E0000, 0x120000
```

- [ ] **Step 3: `ts_types.h`, `config.h`, minimal `main.cpp`** (prints `Tuntun Sahoer boot` then `pinMode(PIN_BUTTON, INPUT_PULLUP)`), smoke test `test_types_compile` asserting `(int)ts::Label::Count == 3`.

- [ ] **Step 4: Verify both envs**

Run: `pio test -e native` → Expected: `1 test cases: 1 succeeded`
Run: `pio run -e esp32cam` → Expected: `SUCCESS`. Confirm in the output that the framework is `framework-arduinoespressif32 @ 3.20017` (Arduino 2.0.17); if PlatformIO resolved another version, pin the one that is 2.0.x and note it in README.

- [ ] **Step 5: Commit** — `git add -A && git commit -m "chore: scaffold PlatformIO project for ESP32-CAM"`

---

### Task 2: Hazard detector (ultrasonic logic)

**Files:**
- Create: `lib/ts_core/src/hazard.h`, `lib/ts_core/src/hazard.cpp`
- Test: `test/test_hazard/test_main.cpp` (replace smoke test)
- Modify: `src/config.h` (add `inline const ts::HazardConfig kHazardCfg{};`)

**Interfaces:**
- Consumes: `ts::Hazard`
- Produces:
```cpp
namespace ts {
struct HazardConfig {
  float obstacleM = 1.5f, fastSpeedMps = 2.5f, fastMaxM = 2.0f, bandM = 0.25f;
  uint32_t dropNoEchoMs = 200, baselineWindowMs = 2000, baselineTimeoutMs = 5000;
  float baselineMinM = 1.0f, baselineMaxM = 3.5f, defaultFloorM = 2.0f, trackAlpha = 0.01f;
  uint32_t sensorFailMs = 10000;
};
struct HazardStatus {
  Hazard hazard; float distanceM;   // filtered; <0 = no echo
  bool dropOffEvent;                // true only on the update that enters DropOff
  bool sensorFailed; bool baselineReady; float floorM;
};
class HazardDetector {
 public:
  explicit HazardDetector(const HazardConfig& cfg = {});
  HazardStatus update(float rawM, uint32_t nowMs);   // rawM < 0 = no echo
};
uint32_t obstacleBeepIntervalMs(float distanceM);    // linear 0.3→100, 1.5→600, clamped
}
```

Rules (from spec):
- Filtered distance = median of last 3 raw readings (no-echo counts as +∞; if median is ∞ → filtered = -1).
- Speed = (filtered 2 samples ago − filtered now) / dt, valid readings only.
- Baseline: from first update, collect valid readings. At ≥ `baselineWindowMs`, if ≥ 5 valid readings in the last window and their median ∈ [1.0, 3.5] → accept. Otherwise keep trying each update until `baselineTimeoutMs`, then floor = 2.0, ready. Before ready, Obstacle/Fast use `defaultFloorM`; DropOff disabled.
- Priority Fast > DropOff > Obstacle > None.
  - Fast: speed > 2.5 and 0 ≤ d < 2.0.
  - DropOff (ready only): d > floor + band, or no-echo continuously ≥ 200 ms. `dropOffEvent` re-arms after a reading inside the band.
  - Obstacle: 0 ≤ d < floor − band and d < 1.5.
- Tracking: d inside band and hazard None → `floor += trackAlpha * (d − floor)`.
- `sensorFailed`: no-echo continuously ≥ 10 000 ms.

- [ ] **Step 1: Write failing tests** (helper `feed(det, rawM, durationMs, &t)` steps 40 ms and returns last status)

```cpp
void test_not_ready_before_window()      { /* 2.0 for 1900 ms */ TEST_ASSERT_FALSE(s.baselineReady); }
void test_baseline_learned_from_floor()  { /* 2.0 for 2100 ms */ TEST_ASSERT_TRUE(s.baselineReady); TEST_ASSERT_FLOAT_WITHIN(0.01, 2.0, s.floorM); }
void test_baseline_rejects_wall_at_boot(){ /* 0.8 for 5100 ms */ TEST_ASSERT_TRUE(s.baselineReady); TEST_ASSERT_FLOAT_WITHIN(0.001, 2.0, s.floorM); }
void test_baseline_fallback_no_echo()    { /* -1 for 5100 ms */  TEST_ASSERT_TRUE(s.baselineReady); TEST_ASSERT_FLOAT_WITHIN(0.001, 2.0, s.floorM); }
void test_obstacle_close()               { /* floor 2.0 learned; 1.0 for 200 ms */ TEST_ASSERT_EQUAL(Hazard::Obstacle, s.hazard); }
void test_no_obstacle_between_1_5_and_band() { /* 1.6 */ TEST_ASSERT_EQUAL(Hazard::None, s.hazard); }
void test_fast_object()                  { /* from 1.95 step −0.12 per 40 ms (3 m/s) */ TEST_ASSERT_EQUAL(Hazard::Fast, s.hazard); }
void test_walking_speed_not_fast()       { /* from 1.95 step −0.06 per 40 ms down to 0.5; assert hazard != Fast at every step */ }
void test_dropoff_far_reading_event_once(){ /* 2.6: first DropOff update has dropOffEvent true, next ones false; back to 2.0 then 2.6 → event true again */ }
void test_dropoff_no_echo_sustained()    { /* -1 for 240 ms */ TEST_ASSERT_EQUAL(Hazard::DropOff, s.hazard); }
void test_single_spike_ignored()         { /* floor 2.0; one -1 then 2.0×3; one 0.5 then 2.0×3 — hazard None every update */ }
void test_sensor_fail()                  { /* -1 for 10100 ms */ TEST_ASSERT_TRUE(s.sensorFailed); }
void test_beep_interval()                { TEST_ASSERT_EQUAL_UINT32(100, obstacleBeepIntervalMs(0.3f)); TEST_ASSERT_EQUAL_UINT32(600, obstacleBeepIntervalMs(1.5f));
                                           TEST_ASSERT_EQUAL_UINT32(350, obstacleBeepIntervalMs(0.9f)); TEST_ASSERT_EQUAL_UINT32(100, obstacleBeepIntervalMs(0.1f));
                                           TEST_ASSERT_EQUAL_UINT32(600, obstacleBeepIntervalMs(3.0f)); }
```

- [ ] **Step 2: Run** `pio test -e native -f test_hazard` → Expected: build FAIL (`hazard.h` not found)
- [ ] **Step 3: Implement `HazardDetector` and `obstacleBeepIntervalMs`** per rules above (fixed-size arrays, no heap).
- [ ] **Step 4: Run** `pio test -e native -f test_hazard` → Expected: all 13 pass
- [ ] **Step 5: Commit** — `feat(core): ultrasonic hazard detector with floor baseline`

---

### Task 3: Announcement filter, force-scan pick, position, debounce

**Files:**
- Create: `lib/ts_core/src/announce.h`, `lib/ts_core/src/announce.cpp`
- Test: `test/test_announce/test_main.cpp`

**Interfaces:**
- Produces:
```cpp
namespace ts {
struct AnnounceConfig { float minConf = 0.7f; uint8_t framesNeeded = 3; uint32_t cooldownMs = 5000; };
class AnnounceFilter {
 public:
  explicit AnnounceFilter(const AnnounceConfig& cfg = {});
  // Call once per inference frame. Returns true and fills *out (best-confidence detection of the chosen label) when one should be spoken.
  bool update(const Detection* dets, size_t n, uint32_t nowMs, Detection* out);
};
bool pickForceScan(const Detection* dets, size_t n, float minConf, Detection* out);  // highest confidence ≥ minConf
Position positionFromCx(float cx);
class Debouncer { public: explicit Debouncer(uint32_t lockoutMs = 400); bool onPress(uint32_t nowMs); };  // true = accepted
}
```
Rules: a label "hits" a frame if any detection of it has conf ≥ 0.7; a miss resets its counter to 0. Eligible = counter ≥ 3 and (never announced or now − last ≥ 5000). Pick by priority Tangga > Orang > Obstacle; at most one per call. Debouncer accepts first press and any press ≥ 400 ms after the last accepted one.

- [ ] **Step 1: Write failing tests**

```cpp
void test_needs_three_frames()   { /* orang 0.8 at t=0,200 → false; t=400 → true, out.label==Orang */ }
void test_low_conf_resets()      { /* 0.8, 0.8, 0.6, 0.8 → false every frame */ }
void test_cooldown()             { /* announce at t=400; frames every 200 ms → false until t>=5400, then true */ }
void test_priority_tangga_first(){ /* tangga 0.75 and orang 0.9 in same 3 frames → out.label==Tangga */ }
void test_force_scan_pick()      { /* {orang .55, tangga .52} → Orang; {orang .4} → false */ }
void test_position()             { TEST_ASSERT_EQUAL(Position::Kiri, positionFromCx(0.1f)); TEST_ASSERT_EQUAL(Position::Depan, positionFromCx(0.33f));
                                   TEST_ASSERT_EQUAL(Position::Depan, positionFromCx(0.5f)); TEST_ASSERT_EQUAL(Position::Kanan, positionFromCx(0.9f)); }
void test_debounce()             { /* onPress(0) true, (100) false, (399) false, (400) true, (500) false */ }
```

- [ ] **Step 2: Run** `pio test -e native -f test_announce` → Expected: build FAIL
- [ ] **Step 3: Implement** in `announce.cpp`.
- [ ] **Step 4: Run** `pio test -e native -f test_announce` → Expected: 7 pass
- [ ] **Step 5: Commit** — `feat(core): announcement filter, force-scan pick, debounce`

---

### Task 4: Indonesian phrase builder

**Files:**
- Create: `lib/ts_core/src/phrase.h`, `lib/ts_core/src/phrase.cpp`
- Test: `test/test_phrase/test_main.cpp`

**Interfaces:**
- Produces:
```cpp
namespace ts {
constexpr size_t kMaxClips = 8;
struct Phrase { const char* clips[kMaxClips]; size_t count = 0; void add(const char* clip); };  // add ignores overflow
extern const char* const kAllClips[];  extern const size_t kAllClipsCount;  // 24 names, no path/extension
Phrase announcePhrase(Label label, Position pos);              // {"orang","kiri"}
Phrase forceScanPhrase(const Detection* top, float distanceM); // top==nullptr → "tidak_ada"; distanceM<0 → "jarak_tidak_terbaca"
void appendDistance(Phrase& p, float distanceM);               // clamp 0..4.0, round half up to 0.1 → nX, koma, nY, meter
Phrase singleClip(const char* clip);
}
```
Clip names (exact, also file names): `orang tangga halangan kiri kanan depan awas turunan tidak_ada n0 … n9 koma meter jarak_tidak_terbaca sensor_error siap`. Label → clip: Tangga→`tangga`, Orang→`orang`, Obstacle→`halangan`.

- [ ] **Step 1: Write failing tests** (helper `assertClips(p, {"…"})`)

```cpp
void test_announce_orang_kiri()     { assertClips(announcePhrase(Label::Orang, Position::Kiri), {"orang","kiri"}); }
void test_obstacle_is_halangan()    { assertClips(announcePhrase(Label::Obstacle, Position::Depan), {"halangan","depan"}); }
void test_force_scan_with_distance(){ Detection d{Label::Orang, .8f, .5f}; assertClips(forceScanPhrase(&d, 1.2f), {"orang","depan","n1","koma","n2","meter"}); }
void test_force_scan_nothing()      { assertClips(forceScanPhrase(nullptr, 1.25f), {"tidak_ada","n1","koma","n3","meter"}); }
void test_force_scan_no_echo()      { assertClips(forceScanPhrase(nullptr, -1.f), {"tidak_ada","jarak_tidak_terbaca"}); }
void test_distance_clamps()         { /* 4.37 → n4 koma n0 meter; 0.04 → n0 koma n0 meter */ }
void test_all_outputs_in_clip_list(){ /* every clip produced by the tests above is in kAllClips; kAllClipsCount == 24 */ }
```

- [ ] **Step 2: Run** `pio test -e native -f test_phrase` → Expected: build FAIL
- [ ] **Step 3: Implement** (use `floorf(m * 10.f + 0.5f)` for rounding).
- [ ] **Step 4: Run** → Expected: 7 pass
- [ ] **Step 5: Commit** — `feat(core): Indonesian phrase builder`

---

### Task 5: WAV parser, audio interrupt policy, alert scheduler

**Files:**
- Create: `lib/ts_core/src/wav.h/.cpp`, `lib/ts_core/src/audio_policy.h/.cpp`
- Test: `test/test_audio_logic/test_main.cpp`

**Interfaces:**
- Consumes: `HazardStatus`, `Hazard`, `PlayKind`, `obstacleBeepIntervalMs`
- Produces:
```cpp
namespace ts {
struct WavInfo { uint32_t sampleRate; uint16_t channels, bitsPerSample; uint32_t dataOffset, dataSize; };
bool parseWav(const uint8_t* buf, size_t len, WavInfo* out);  // walks chunks; true only for PCM(1) 16000 Hz mono 16-bit

bool shouldPreempt(PlayKind playing, PlayKind incoming);

enum class AlertAction : uint8_t { None, ObstacleBeep, FastBeep, DropOffSeq, SensorError };
class AlertScheduler {
 public:
  AlertAction update(const HazardStatus& s, uint32_t nowMs);  // call every ultrasonic cycle
};
}
```
`shouldPreempt` table (playing → incoming that returns true): Idle → all except Idle; CameraSpeech → ObstacleBeep, DropOffSeq, FastBeep, PrioritySpeech; PrioritySpeech → DropOffSeq, FastBeep; ObstacleBeep → DropOffSeq, FastBeep, PrioritySpeech; DropOffSeq → FastBeep; FastBeep → none.
`AlertScheduler`: `dropOffEvent` → DropOffSeq (takes precedence that cycle); Fast → FastBeep at first Fast cycle, then every 300 ms; Obstacle → ObstacleBeep at first cycle, then every `obstacleBeepIntervalMs(d)`; `sensorFailed` → SensorError at onset, then every 60 000 ms (only when no other action that cycle).

- [ ] **Step 1: Write failing tests**

```cpp
void test_wav_basic()                 { /* 44-byte header 16000/1/16, 100 data bytes → true, dataOffset 44, dataSize 100 */ }
void test_wav_skips_unknown_chunks()  { /* RIFF/WAVE, fmt (16), FLLR (12 bytes), data → dataOffset 44+8+12 */ }
void test_wav_rejects_format()        { /* 44100 Hz → false; stereo → false; 8-bit → false */ }
void test_wav_truncated()             { /* first 20 bytes only → false */ }
void test_preempt_table()             { /* assert every row above, plus FastBeep never preempted, CameraSpeech never preempts anything but Idle */ }
void test_sched_obstacle_cadence()    { /* Obstacle d=0.3 at t=0,40,80,120 → Beep,None,None,Beep (interval 100) */ }
void test_sched_fast_cadence()        { /* Fast at t=0..680 step 40 → FastBeep exactly at t=0, 320, 640; None otherwise */ }
void test_sched_dropoff_once()        { /* dropOffEvent at t=0 → DropOffSeq; DropOff without event at t=40 → None */ }
void test_sched_sensor_error_repeat() { /* sensorFailed at t=0 → SensorError; t=30000 → None; t=60000 → SensorError */ }
```

- [ ] **Step 2: Run** `pio test -e native -f test_audio_logic` → Expected: build FAIL
- [ ] **Step 3: Implement** `parseWav`, `shouldPreempt`, `AlertScheduler`.
- [ ] **Step 4: Run** `pio test -e native` (all suites) → Expected: all pass
- [ ] **Step 5: Commit** — `feat(core): WAV parser, audio preempt policy, alert scheduler`

---

### Task 6: Voice clips

**Files:**
- Create: `tools/make_voice.sh`, `data/audio/*.wav` (24 files)

- [ ] **Step 1: Write `tools/make_voice.sh`** — bash, `set -euo pipefail`; a `name|text` table matching `kAllClips` exactly:
  `orang|orang`, `tangga|tangga`, `halangan|halangan`, `kiri|kiri`, `kanan|kanan`, `depan|depan`, `awas|awas`, `turunan|turunan`, `tidak_ada|tidak ada apa-apa`, `n0|nol` … `n9|sembilan` (satu dua tiga empat lima enam tujuh delapan), `koma|koma`, `meter|meter`, `jarak_tidak_terbaca|jarak tidak terbaca`, `sensor_error|sensor jarak bermasalah`, `siap|siap`.
  For each: `say -v Damayanti -r 190 -o "$tmp/x.aiff" "$text"` then `afconvert -f WAVE -d LEI16@16000 -c 1 "$tmp/x.aiff" "data/audio/$name.wav"`. Temp dir via `mktemp -d`, removed on exit. Script resolves repo root from its own path.

- [ ] **Step 2: Run** `bash tools/make_voice.sh && ls data/audio | wc -l` → Expected: `24`
- [ ] **Step 3: Verify format** `afinfo data/audio/orang.wav` → Expected: `1 ch, 16000 Hz, Int16`; total size `du -ch data/audio/*.wav | tail -1` under 1 MB (partition is 1.125 MB).
- [ ] **Step 4: Commit** — `feat: Indonesian voice clips generated with Damayanti`

---

### Task 7: Audio output (I2S, tones, WAV playback, audio task)

**Files:**
- Create: `src/audio.h`, `src/audio.cpp`, `src/shared_state.h`
- Modify: `src/main.cpp`

**Interfaces:**
- Consumes: `ts::Phrase`, `ts::PlayKind`, `ts::shouldPreempt`, `ts::parseWav`
- Produces:
```cpp
bool audioBegin();                                            // LittleFS.begin(false), I2S install, start audioTask (core 0, prio 4, stack 4096)
void audioRequest(ts::PlayKind kind, const ts::Phrase* phrase = nullptr);  // non-blocking; phrase copied
ts::PlayKind audioNowPlaying();
```
`shared_state.h`: `extern std::atomic<float> g_distanceM; extern std::atomic<uint8_t> g_hazard;` (defined in `main.cpp`).

Behavior: requests go into a 1-slot "pending" mailbox guarded by a spinlock; a new request replaces the pending one only if `shouldPreempt(pendingKind, newKind)` or pending is Idle. The task plays in chunks of 256 samples (`i2s_write`, portMAX_DELAY); between chunks it checks pending and aborts current playback when `shouldPreempt(now, pending)`. Tones: sine at `AUDIO_VOLUME`, 5 ms linear fade in/out. DropOffSeq = 600 Hz tone + 400 Hz tone + clips `awas`, `turunan`. Missing/invalid clip: `log_w("clip missing: %s")`, skip it. After playback, write 256 zero samples then `i2s_zero_dma_buffer`. I2S: `I2S_NUM_0`, master TX, `I2S_CHANNEL_FMT_ONLY_LEFT`, `I2S_COMM_FORMAT_STAND_I2S`, 8 DMA buffers × 256.

- [ ] **Step 1: Implement `audio.cpp`, `shared_state.h`**; `main.cpp` calls `audioBegin()` then `audioRequest(PrioritySpeech, singleClip("siap"))`, `loop()` calls `vTaskDelete(nullptr)`.
- [ ] **Step 2: Build** `pio run -e esp32cam` → Expected: `SUCCESS`
- [ ] **Step 3: Flash and check on device** (follow upload steps in Task 10 README): `pio run -t uploadfs && pio run -t upload && pio device monitor` → Expected: speaker says "siap" at boot; no `clip missing` log.
- [ ] **Step 4: Missing-clip check** — erase FS (`pio run -t erase`, reflash app only) → Expected: log `clip missing: siap`, no crash/reboot. Re-run `uploadfs` afterwards.
- [ ] **Step 5: Commit** — `feat: I2S audio task with preemptive playback`

> Steps 3–4 need hardware. If running without the board, stop after Step 2, commit, and list Steps 3–4 in the hand-off as pending manual checks.

---

### Task 8: Ultrasonic task

**Files:**
- Create: `src/ultrasonic.h`, `src/ultrasonic.cpp`
- Modify: `src/main.cpp`, `src/config.h`

**Interfaces:**
- Consumes: `HazardDetector`, `AlertScheduler`, `audioRequest`, `g_distanceM`, `g_hazard`
- Produces: `void ultrasonicBegin();` (pins + starts `ultrasonicTask` core 0, prio 5, stack 3072), `float ultrasonicReadM();` (−1 on timeout; `pulseIn(PIN_ECHO, HIGH, ECHO_TIMEOUT_US) * 0.000343f / 2`)

Loop with `vTaskDelayUntil` at 40 ms: read → `HazardDetector::update` → store `g_distanceM`, `g_hazard` → `AlertScheduler::update` → map AlertAction to `audioRequest` (SensorError → `PrioritySpeech` with `singleClip("sensor_error")`). Play `siap` when `baselineReady` first becomes true (move it here from Task 7's boot call). Log distance/hazard at most every 500 ms.

- [ ] **Step 1: Implement**, wire into `setup()`.
- [ ] **Step 2: Build** `pio run -e esp32cam` → Expected: `SUCCESS`
- [ ] **Step 3: Device check** (sensor at 35–40° down): "siap" after ~2 s; hand at 1 m → beeps, faster at 0.3 m; tilt sensor up into open air → drop-off tones + "awas, turunan" once; serial shows distance ≈ floor at rest with no beeps.
- [ ] **Step 4: Commit** — `feat: ultrasonic task with hazard beeps`

---

### Task 9: Detector (stub + Edge Impulse), vision task, force-scan button

**Files:**
- Create: `src/detector.h`, `src/detector_stub.cpp`, `src/detector_ei.cpp`, `src/camera_pins.h`, `src/vision.h`, `src/vision.cpp`
- Modify: `src/main.cpp`

**Interfaces:**
- Consumes: `AnnounceFilter`, `pickForceScan`, `positionFromCx`, `Debouncer`, `announcePhrase`, `forceScanPhrase`, `audioRequest`, `audioNowPlaying`, `g_distanceM`, `g_hazard`
- Produces:
```cpp
bool detectorBegin();                                             // EI: camera init; stub: true
bool detectorHasModel();
bool detect(ts::Detection* out, size_t max, size_t* n);           // stub: *n=0, true
void visionBegin();                                               // button ISR + visionTask core 1, prio 2, stack 8192
```
Model selection: both detector files start with a guard on the literal header (so PlatformIO's LDF sees the include and adds the library when present):
```cpp
// detector_ei.cpp
#if __has_include(<tuntun-sahoer_inferencing.h>)
#include <tuntun-sahoer_inferencing.h>
...
#endif
// detector_stub.cpp
#if !__has_include(<tuntun-sahoer_inferencing.h>)
...
#endif
```
EI implementation: AI-Thinker pin map in `camera_pins.h`; `PIXFORMAT_JPEG`, `FRAMESIZE_QVGA`, `fb_count 1`, frame buffer in PSRAM; `fmt2rgb888` into a PSRAM buffer; center-crop 240×240 and nearest-neighbor resize to `EI_CLASSIFIER_INPUT_WIDTH×HEIGHT`; `signal_t.get_data` packs `(r<<16)|(g<<8)|b` as float (as in EI's ESP32 camera example); `run_classifier`; map `bb.label` strings `"tangga"/"orang"/"obstacle"` to `Label` (unknown → skip); `cx = (bb.x + bb.width/2.0f) / EI_CLASSIFIER_INPUT_WIDTH`.

Vision task loop:
1. If button flag set (ISR on FALLING stores `millis()`; task applies `Debouncer`) → `detect` → `pickForceScan(…, 0.5f, …)` → `audioRequest(PrioritySpeech, forceScanPhrase(found ? &top : nullptr, g_distanceM))`.
2. Else `detect` → `AnnounceFilter::update` → if true and `g_hazard == None` and `audioNowPlaying() == Idle` → `audioRequest(CameraSpeech, announcePhrase(label, positionFromCx(cx)))`.
3. With stub: `vTaskDelay(100 ms)` per loop; log `no model installed` once at start.

- [ ] **Step 1: Implement**; wire `detectorBegin()` and `visionBegin()` into `setup()` (detector failure logs and continues — ultrasonic must keep running).
- [ ] **Step 2: Build with stub** `pio run -e esp32cam` → Expected: `SUCCESS`, and `detector_stub.cpp` compiled (check `pio run -v | grep detector_`).
- [ ] **Step 3: Device check (stub):** press button → "tidak ada apa-apa, <distance> meter"; press 5× quickly → at most one answer per 400 ms; while hand at 0.5 m (obstacle beeping), press → answer plays without obstacle beeps cutting it.
- [ ] **Step 4: Commit** — `feat: vision task, detector stub/EI, force-scan button`

> The EI branch can only be compile-checked once the user exports the library. Say so in the hand-off; do not fake a library to compile it.

---

### Task 10: README

**Files:**
- Create: `README.md`

Contents (short sections): what it is + safety line from the source spec; wiring pointer to `tuntun-sahoer.md` with the **35–40° tilt** change and why; build (`pio run`), tests (`pio test -e native`), clips (`bash tools/make_voice.sh`, `pio run -t uploadfs`), upload procedure (unplug GPIO3 button + GPIO12 ECHO, GPIO0→GND, upload, remove link, reset, reconnect); boot ("stand facing open floor until you hear *siap*"); Edge Impulse: train FOMO on `edge_impulse_coco.zip`, name the project `tuntun-sahoer`, export **Arduino library**, unzip into `lib/` so `lib/tuntun-sahoer_inferencing/` exists, rebuild — the stub is replaced automatically; tuning table pointing to `src/config.h`; troubleshooting pointer to the source spec.

- [ ] **Step 1: Write README.md**
- [ ] **Step 2: Final verification** `pio test -e native && pio run -e esp32cam` → Expected: all tests pass, `SUCCESS`
- [ ] **Step 3: Commit** — `docs: README with build, flash, model and tuning steps`
