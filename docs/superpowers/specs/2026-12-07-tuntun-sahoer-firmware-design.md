# Tuntun Sahoer — Firmware Design

**Tuntun Sahoer** = Smart Assistance Hazard Offline Edge Recognition.
Source spec: `tuntun-sahoer.md` (hardware, wiring, behavior, tuning values). This document records how the firmware is built and where it departs from that spec.

## Intent

A wearable/handheld aid for blind users on an AI-Thinker ESP32-CAM. It warns about obstacles, fast-approaching objects and drop-offs with beeps (ultrasonic), and announces people, stairs and obstacles in Indonesian speech (camera + Edge Impulse model). Everything runs offline on the device.

It is an extra aid, not a replacement for a cane or guide.

## Goals

- PlatformIO project that builds and flashes to an AI-Thinker ESP32-CAM (with PSRAM).
- Ultrasonic warnings that are fast (~40 ms cycle) and never delayed by the camera.
- Camera announcements in Indonesian for the three dataset classes.
- Force-scan button: immediate announcement plus spoken distance.
- Builds before the real model exists (stub detector), and switches to the real Edge Impulse library when it is dropped into `lib/`.
- Pure decision logic covered by host-side unit tests.

## Non-goals

- Training the model (done by the user in Edge Impulse Studio).
- Wi-Fi, Bluetooth, web UI, OTA, phone app.
- Stairs up vs. down distinction from the camera (dataset has a single `tangga` class).
- Battery management.

## Anti-goals (failure even if it "works")

- A camera inference or a speech clip delaying or masking an ultrasonic warning.
- Constant false alarms (repeated announcements, drop-off beeps on normal floor) — users switch off devices that cry wolf.
- A device that silently stops working (sensor failure must be audible, not silent).

## Constraints

- Board: AI-Thinker ESP32-CAM, 4 MB flash, 4 MB PSRAM, pins fixed by the source spec:
  GPIO2 TRIG, GPIO12 ECHO (via divider), GPIO3 button (INPUT_PULLUP), GPIO13/14/15 I2S DIN/BCLK/LRC.
- GPIO3 is UART RX → serial is TX-only (log output, no input).
- 5 V 2 A supply; brownouts are a known risk (camera + amp peaks).
- Edge Impulse Arduino export targets Arduino-ESP32 2.0.x.

## Approaches considered

Model type (decided by user):
- **A. Object detection (FOMO) on the existing COCO dataset — chosen.** Uses the 360 labeled 160×160 images as-is (`tangga` 135, `orang` 163, `obstacle` 161 boxes). Gives rough position in frame. Cannot distinguish stairs up/down.
- B. Image classification as in the source spec (`human`, `stairs_up`, `stairs_down`, `clear`) — rejected: requires re-sorting the data and collecting a new `clear` class before anything runs.

Software stack (decided by user):
- **1. PlatformIO + Arduino framework on the official `espressif32` platform (Arduino-ESP32 2.0.x) — chosen.** Matches what Edge Impulse Arduino exports are built against; `esp32-camera`, legacy I2S driver, LittleFS and pinned FreeRTOS tasks all available.
- 2. `pioarduino` / Arduino-ESP32 3.x — rejected: I2S API rewrite and recurring EI library build issues; no gain here.
- 3. Native ESP-IDF + EI C++ SDK — rejected: far more boilerplate for the same behavior.

Speech language (decided by user): **Indonesian.**

## Design

### Project layout

```
platformio.ini          envs: esp32cam (device), native (host unit tests)
partitions.csv          custom: no OTA, big app, LittleFS for audio
data/audio/*.wav        16 kHz mono 16-bit PCM clips (uploaded with `pio run -t uploadfs`)
tools/make_voice.sh     regenerates clips with macOS `say -v Damayanti` + afconvert
lib/ts_core/            pure logic, no Arduino deps — unit tested on host
lib/<ei-export>/        user drops Edge Impulse Arduino library here (absent at first)
src/                    hardware glue: main, ultrasonic, audio, camera/detector, button
test/                   Unity tests run with `pio test -e native`
README.md               build, flash, uploadfs, model drop-in, wiring pointer
```

### Tasks and priority (FreeRTOS)

| Task | Core | Priority | Job |
|---|---|---|---|
| `ultrasonicTask` | 0 | high | trigger/measure every ~40 ms, run hazard logic, post beep requests |
| `audioTask` | 0 | medium | owns I2S; plays beeps and speech from a request queue |
| `visionTask` | 1 | low | capture → inference → announcement filter → post speech requests |
| button | ISR on GPIO3 (falling) → flag/notify `visionTask` | | 400 ms lockout |

**Audio priority rule:** two request channels — *alert* (ultrasonic) and *speech* (camera / force scan). Playback is chunked (~10–20 ms of samples per `i2s_write`); the task checks the alert channel between chunks.

| Playing now | Interrupted by | Not interrupted by |
|---|---|---|
| Routine camera speech | any alert (speech dropped, not resumed) | — |
| Force-scan answer | fast-object, drop-off | obstacle beeps (paused while the answer plays) *(my call)* |
| Drop-off sequence (two-tone + "awas, turunan") | fast-object | obstacle beeps, any speech *(my call)* |
| Fast-object beeps | — | everything |

While any ultrasonic hazard is active, new routine camera announcements are suppressed (not queued). Force-scan answers are always queued.

### Ultrasonic logic (`ts_core`)

- **Mounting (departs from source spec):** chest-worn at ~1.3 m *(my call — user did not specify)*, sensor tilted **35–40° downward** (not 15–20°), so the floor sits ~2 m ahead, inside reliable HC-SR04 range. README and `config.h` document the angle; the 15–20° value from the source spec would put the floor past ~4 m and cause constant false drop-off alarms.
- Measurement: TRIG 10 µs pulse, `pulseIn` on ECHO with ~25 ms timeout (≈4 m). Median of last 3 readings to reject spikes; timeouts recorded as "no echo".
- Approach speed: `(d_prev − d_now) / dt` on filtered distance, smoothed over a short window.
- **Floor band:** the floor baseline (expected ≈2 m) defines an expected band (baseline ± margin, e.g. ±0.25 m). Readings inside the band are "normal floor".
- Hazard states (highest wins):
  1. **Fast object:** closing > **2.5 m/s** (raised from the spec's 1.5 m/s so the user's own brisk walking, ≈1.5 m/s, does not trigger it) and distance < 2 m → rapid high-pitch triple beep.
  2. **Drop-off:** reading above the floor band by a margin, or no-echo sustained for several cycles (≈200 ms) after a valid baseline → alert sequence: low two-tone, then spoken "awas, turunan". Once per event (re-armed after floor readings return).
  3. **Obstacle:** distance below the floor band **and** < 1.5 m → beep with interval scaled by distance (≈100 ms at 0.3 m → ≈600 ms at 1.5 m), fixed tone. (With the steeper tilt, obstacle range ahead is shorter; accepted trade-off.)
  4. None → silent.
- Floor baseline: learned at boot over the first ~2 s (median of in-range readings) — user stands facing open floor at power-on, "siap" plays when learned. Then slowly tracked while readings are within the band and no hazard is active. If no baseline can be learned in 5 s, fall back to the configured default (2.0 m) and continue.
- Sensor failure: if every reading is no-echo for > 10 s, say "sensor jarak bermasalah" once per minute.

### Vision logic

- Camera: `esp32-camera` AI-Thinker pin map, JPEG QVGA into PSRAM, decoded to RGB888 and center-crop/resized to the model input size (`EI_CLASSIFIER_INPUT_WIDTH/HEIGHT`, expected 160×160; grayscale conversion handled by the EI signal pipeline if the impulse is grayscale).
- Detector interface in `src/detector.h`: `bool detect(Detection* out, size_t max, size_t* n)` where `Detection {label, confidence, cx}` (cx = horizontal center 0..1).
  - `detector_ei.cpp`: real implementation, compiled when the EI header is found (`__has_include(TS_EI_HEADER)`, macro defaults to `<tuntun-sahoer_inferencing.h>`; user names the EI project `tuntun-sahoer` or overrides the macro in `platformio.ini`).
  - `detector_stub.cpp`: used otherwise; returns no detections and logs once "no model installed". Firmware remains fully usable for ultrasonic.
- Announcement filter (`ts_core`), per label:
  - confidence ≥ 0.7 in **3 consecutive frames** → announce,
  - same label not repeated within **5 s** cooldown,
  - multiple labels in one frame: priority `tangga` > `orang` > `obstacle`, at most one announcement per frame cycle.
- Position word *(my call)*: from FOMO centroid `cx`: `< 0.33` "kiri", `> 0.67` "kanan", else "depan". E.g. "orang, kiri".

### Force scan (button)

- Debounced in software with 400 ms lockout.
- Runs inference immediately (next frame), ignores consecutive-frame rule and cooldown.
- Announces top detection if confidence ≥ 0.5, else "tidak ada apa-apa".
- Appends current ultrasonic distance: "orang, depan, satu koma dua meter". If no echo: "jarak tidak terbaca" *(my call)*.
- Never blocks ultrasonic warnings (it only posts speech).

### Speech clips (Indonesian)

Generated by `tools/make_voice.sh` with macOS voice **Damayanti** (id_ID), converted to 16 kHz mono 16-bit WAV, stored in `data/audio/` and LittleFS. Users may replace any file with their own recording of the same name.

| File | Text |
|---|---|
| `orang.wav` | orang |
| `tangga.wav` | tangga |
| `halangan.wav` | halangan (camera `obstacle` class) |
| `kiri.wav` / `kanan.wav` / `depan.wav` | kiri / kanan / depan |
| `awas.wav` | awas |
| `turunan.wav` | turunan |
| `tidak_ada.wav` | tidak ada apa-apa |
| `n0.wav` … `n9.wav` | nol … sembilan |
| `koma.wav` | koma |
| `meter.wav` | meter |
| `jarak_tidak_terbaca.wav` | jarak tidak terbaca |
| `sensor_error.wav` | sensor jarak bermasalah |
| `siap.wav` | siap (boot complete) |

Distance speech: one decimal, clamped 0.0–4.0 m → `[n<int>, koma, n<dec>, meter]`. The phrase builder lives in `ts_core` and is unit tested.

Beeps: sine waves generated in code (with short fade in/out to avoid clicks), not stored files.

### Audio output

Legacy `driver/i2s.h`, I2S0 master TX, 16 kHz, 16-bit, mono (left channel), pins BCLK 14 / LRC 15 / DIN 13. WAV header parsed (expect PCM 16 kHz mono 16-bit; others rejected with a log line). Software volume scale constant in config.

### Partitions

`partitions.csv` (4 MB): nvs 20 KB, app0 ~2.8 MB (factory, no OTA), littlefs ~1.1 MB. Exact offsets left to the builder; app must fit EI model + TFLite Micro + camera.

### Configuration

All tuning values from the source spec live in `src/config.h` (thresholds, intervals, cooldowns, pins, volume, model header macro), so tuning needs no code reading.

### Boot and upload notes

- `Serial.begin(115200)` TX-only; GPIO3 reconfigured as `INPUT_PULLUP` after serial init.
- Brownout detector left enabled; README points to the power section of the source spec.
- Upload procedure from source spec (unplug GPIO3 button and GPIO12 ECHO, GPIO0→GND) copied into README, plus `pio run -t uploadfs` for clips.

### Testing

- `pio test -e native` (Unity): ultrasonic filter/speed/hazard state machine, floor band and drop-off baseline, audio interrupt rules (the table above, as a pure function), announcement filter (consecutive frames, cooldown, priority), position word, distance phrase builder, button debounce.
- `pio run -e esp32cam` must compile with the stub detector (no EI library present).
- On-device checks are manual (listed in README): beeps scale with distance, speech interrupted by beep, button announcement with distance.

## Left to the builder

- Exact task stack sizes, queue depths, partition offsets.
- Beep frequencies and pattern timings (within the behaviors above).
- Image crop/resize implementation details (follow the EI ESP32 camera example).
- Log format.
