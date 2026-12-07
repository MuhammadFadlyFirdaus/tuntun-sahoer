# Web UI Debugger Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A debug-only build where the ESP32-CAM runs a Wi-Fi AP and serves a phone page with the camera stream (model boxes overlaid) and live telemetry.

**Architecture:** Pure pieces (echo conversion, speed in `HazardStatus`, detection boxes, telemetry JSON) go in `lib/ts_core` with host tests. Echo timing moves to a GPIO-interrupt in both builds. Camera init moves to `src/camera.cpp`. Everything Wi-Fi/web is in `src/debug_web.cpp` behind `TS_DEBUG_WEB`, built only by `env:esp32cam-debug`.

**Tech Stack:** Arduino-ESP32 2.0.17, `esp_http_server` (two instances), `WiFi` AP, esp32-camera, Unity.

**Spec:** `docs/superpowers/specs/2026-12-07-web-debugger-design.md`

## Global Constraints

- Normal build (`env:esp32cam`) must contain no Wi-Fi/web code; `TS_DEBUG_WEB` guards all of it.
- AP: SSID `TuntunSahoer-debug`, password `tuntun123`, IP 192.168.4.1, max 2 clients, TX power `WIFI_POWER_8_5dBm`.
- HTTP: port 80 `/` and `/status`; port 81 `/stream`; httpd tasks on core 1; `max_open_sockets` 3 each.
- Telemetry JSON field names exactly as in the spec; page polls `/status` every 200 ms.
- Ultrasonic cycle `loopMs` ≤ 50 ms with the stream open.
- Partitions unchanged.

## Review Focus

1. **Phone drops Wi-Fi mid-stream** → stream handler returns on send error, frees nothing it doesn't own, server keeps serving; page reconnects. (Task 5 manual check.)
2. **No echo at all** (sensor unplugged) → ISR never fires, task times out at 25 ms, reports −1; `dist` is `-1.00` in JSON. Pinned by `test_json_no_echo` (Task 2) and `test_echo_zero_is_no_echo` (Task 1).
3. **More detections than fit / very long phrase** → JSON builder returns 0 instead of a truncated document; dets capped at 10. Pinned by `test_json_buffer_too_small` (Task 2).
4. **Echo pulse still high at timeout** (HC-SR04 holds ~38 ms with no target) → treated as no echo, next trigger not confused by a late falling edge. Ultrasonic ISR state reset each cycle (Task 3).
5. **Stream opened before the first frame exists** → handler waits for `frameSeq > 0`, no null JPEG sent (Task 5).

---

### Task 1: ts_core — echo conversion, speed in status, detection box

**Files:** Modify `lib/ts_core/src/ts_types.h`, `hazard.h`, `hazard.cpp`; Test `test/test_hazard/test_main.cpp`

**Interfaces — Produces:**
- `struct Detection { Label label; float confidence; float cx; float x = 0, y = 0, w = 0, h = 0; };` (box normalised 0..1 of model input)
- `HazardStatus::speedMps` (closing speed, m/s, 0 when unknown)
- `float echoUsToMeters(uint32_t us);` — `us * 0.000343 / 2`; `0` → `-1`

- [ ] Step 1: tests `test_fast_object_reports_speed` (during the 3 m/s run some status has `speedMps` within 0.3 of 3.0), `test_echo_zero_is_no_echo` (`echoUsToMeters(0) == -1`), `test_echo_conversion` (`echoUsToMeters(5831)` within 0.005 of 1.0).
- [ ] Step 2: run `pio test -e native -f test_hazard` → build FAIL.
- [ ] Step 3: implement.
- [ ] Step 4: `pio test -e native` → all pass.
- [ ] Step 5: commit `feat(core): speed in hazard status, echo conversion, detection box`.

### Task 2: ts_core — telemetry JSON

**Files:** Create `lib/ts_core/src/telemetry.h/.cpp`; Test `test/test_telemetry/test_main.cpp`

**Interfaces — Produces:**
```cpp
namespace ts {
constexpr size_t kMaxTelemetryDets = 10;
struct Telemetry {
  uint32_t t; float dist, floor, speed; Hazard hazard; bool baseline, sensorFail;
  PlayKind playing; char lastPhrase[64]; uint32_t buttonMs;
  bool model; uint32_t inferMs; float fps; uint32_t frameSeq;
  Detection dets[kMaxTelemetryDets]; size_t nDets;
  uint32_t heap, psram; uint8_t clients; uint32_t loopMs; const char* reset;
};
size_t buildStatusJson(const Telemetry& t, char* buf, size_t len);  // bytes written (no NUL); 0 if it doesn't fit
const char* labelName(Label);        // tangga|orang|obstacle
const char* hazardName(Hazard);      // none|obstacle|dropoff|fast
const char* playKindName(PlayKind);  // idle|camera|priority|obstacle|dropoff|fast
void phraseToText(const Phrase& p, char* buf, size_t len);  // clips joined by spaces, truncated safely
}
```
Floats: distances/speed `%.2f`, conf `%.2f`, box `%.3f`, fps `%.1f`. Booleans `true/false`. Strings are fixed names or phrase text (clip names only — no escaping needed beyond that; builder asserts no `"` in lastPhrase by construction).

- [ ] Step 1: tests — `test_json_fields` (strstr for `"dist":1.23`, `"hazard":"obstacle"`, `"playing":"priority"`, `"lastPhrase":"orang kiri"`, `"model":true`, `"reset":"poweron"`, `"loopMs":41`); `test_json_no_echo` (`"dist":-1.00`); `test_json_dets` (two dets → `"dets":[{"label":"orang","conf":0.82,"x":0.100,...},{...}]`, and empty → `"dets":[]`); `test_json_buffer_too_small` (len 50 → returns 0); `test_phrase_to_text` (`{"orang","kiri"}` → `orang kiri`; empty → ``).
- [ ] Step 2: run → build FAIL. Step 3: implement with `snprintf` appends, checking each return. Step 4: `pio test -e native` → pass. Step 5: commit `feat(core): telemetry JSON builder`.

### Task 3: Interrupt echo timing + extended shared state

**Files:** Modify `src/ultrasonic.cpp`, `src/shared_state.h`, `src/main.cpp`, `src/audio.h/.cpp`

**Interfaces — Produces:**
- `shared_state.h` adds `g_floorM`, `g_speedMps` (`std::atomic<float>`), `g_baselineReady`, `g_sensorFailed` (`std::atomic<bool>`), `g_loopMaxMs` (`std::atomic<uint32_t>`, max cycle over last second).
- `audio.h` adds `void audioLastPhrase(char* buf, size_t len);` (text of the last speech/sequence started, via `phraseToText`; beeps don't change it).

Echo: `attachInterrupt(PIN_ECHO, isr, CHANGE)`; ISR records rise/fall `esp_timer_get_time()` and on fall `vTaskNotifyGiveFromISR` to the ultrasonic task. Each cycle: reset ISR state (`armed=true`, `rise=0`), trigger, `ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(25+2))`; no notification or no rise → −1; else `echoUsToMeters(fall − rise)`, and `> ECHO_TIMEOUT_US` → −1. Ignore edges while `!armed`.
`loopMs`: measure from one cycle start to the next; keep max, publish and reset every 1000 ms.

- [ ] Step 1: implement. Step 2: `pio run -e esp32cam` → SUCCESS. Step 3: `pio test -e native` → pass. Step 4: commit `feat: interrupt-timed ultrasonic echo, extended shared state`.

### Task 4: Camera module, boxes from EI, frame sharing

**Files:** Create `src/camera.h/.cpp`, `src/frame_share.h/.cpp`; Modify `src/detector_ei.cpp`, `src/detector_stub.cpp`, `src/detector.h`, `src/vision.cpp`, `src/main.cpp`

**Interfaces — Produces:**
- `bool cameraBegin();` (config moved from detector_ei, idempotent) / `camera_fb_t* cameraGrab();` / `void cameraRelease(camera_fb_t*);`
- `detector.h`: `bool detectFrame(camera_fb_t* fb, ts::Detection* out, size_t max, size_t* n, uint32_t* inferMs);` — EI runs on the given frame; stub returns n=0. `detect()` is removed; vision owns grabbing.
- `frame_share.h` (compiled only with `TS_DEBUG_WEB`): `void framePublish(const uint8_t* jpg, size_t len, const ts::Detection* d, size_t n, uint32_t inferMs);` `bool frameCopyLatest(uint32_t afterSeq, uint8_t** jpg, size_t* len, uint32_t* seq, TickType_t wait);` (caller frees with `free`), `void frameDetections(ts::Telemetry& t);` (fills dets, nDets, inferMs, fps, frameSeq). Buffer in PSRAM, guarded by a FreeRTOS mutex; fps from the last 10 publish timestamps.
- `vision.cpp`: grabs only when `detectorHasModel()` or `TS_DEBUG_WEB`; in debug without model, ~10 fps (`vTaskDelay(100)`); publishes each frame in debug. Records accepted button press ms → `std::atomic<uint32_t> g_buttonMs` (in shared_state).
- `main.cpp`: debug build calls `cameraBegin()` even without a model.
- EI box: `x = bb.x / W, y = bb.y / H, w = bb.width / W, h = bb.height / H`.

- [ ] Step 1: implement. Step 2: `pio run -e esp32cam` → SUCCESS, and stub build still never references `esp_camera_init` (nm on `camera.cpp.o` is fine, but `cameraBegin` must not be called: grep main/vision). Step 3: EI path compile check in scratch with the stand-in header (as before). Step 4: commit `refactor: camera module, frame-driven detector, frame sharing for debug`.

### Task 5: Debug web server, AP, page

**Files:** Modify `platformio.ini`, `src/config.h`, `src/main.cpp`; Create `src/debug_web.h/.cpp`, `src/debug_page.h`

**Interfaces — Consumes:** everything above. **Produces:** `void debugWebBegin();` (no-op unless `TS_DEBUG_WEB`).

- `platformio.ini`: `[env:esp32cam-debug]` `extends = env:esp32cam`, `build_flags = ${env:esp32cam.build_flags} -DTS_DEBUG_WEB=1`.
- `debugWebBegin`: `WiFi.mode(WIFI_AP)`, `softAP(SSID, PASS, 1, 0, 2)`, `setTxPower(WIFI_POWER_8_5dBm)`; httpd A (port 80, ctrl_port 32768, core 1): `/` → page (text/html), `/status` → `buildStatusJson` from shared state + `audioNowPlaying` + `audioLastPhrase` + `frameDetections` + `ESP.getFreeHeap/getFreePsram` + `WiFi.softAPgetStationNum` + `esp_reset_reason` name, with `Cache-Control: no-store`; httpd B (port 81, ctrl_port 32769, core 1): `/stream` multipart `multipart/x-mixed-replace;boundary=tsframe`, loop `frameCopyLatest(seq, …, 1000 ms)` → send part; return on any send error.
- `debug_page.h`: `static const char kDebugPage[] = R"HTML(...)HTML";` — mobile dark page per spec: `<img>` on `http://<host>:81/stream` + `<canvas>` overlay (draw centre-square crop outline: model sees x∈[40,280] of 320; boxes mapped into it, label + conf), stat grid (distance big, hazard badge coloured none=grey obstacle=amber dropoff=red fast=magenta, floor, speed, baseline, sensor, playing, last phrase, button "Xs ago", model, infer ms, fps, heap/psram, clients, loopMs (red if > 50), reset), 10 s distance sparkline with floor band and 1.5 m line, "disconnected" badge on fetch failure, stream reconnect on `img.onerror` after 1 s.
- Boot log prints `debug UI: join TuntunSahoer-debug / tuntun123, open http://192.168.4.1`.

- [ ] Step 1: implement. Step 2: `pio run -e esp32cam-debug` → SUCCESS; `pio run -e esp32cam` → SUCCESS and its firmware has no `WiFi` symbols (`nm firmware.elf | grep -c softAP` → 0). Step 3: device check (needs board): phone page shows stream + telemetry; `loopMs ≤ 50`; close/reopen tab works. Step 4: commit `feat: Wi-Fi AP web debugger (debug build only)`.

### Task 6: README

- [ ] Step 1: README section "Web debugger": build/flash `pio run -e esp32cam-debug -t upload` (+ `uploadfs` unchanged), join AP, URL, what each field means, "don't wear the debug build as your daily device". Step 2: `pio test -e native && pio run -e esp32cam && pio run -e esp32cam-debug` → all pass. Step 3: commit `docs: web debugger usage`.
