# Tuntun Sahoer — Web UI Debugger Design

Builds on `2026-12-07-tuntun-sahoer-firmware-design.md` (which listed Wi-Fi/web UI as a non-goal for the wearable build; that still holds — this lives only in a separate debug build).

## Intent

While wearing or holding the device, the developer opens a page on their phone and sees what the camera sees (with the model's boxes drawn on it) and the live sensor telemetry, to tune thresholds and check the model without a serial cable.

## Goals

- Phone joins a Wi-Fi network created by the board; one page shows camera view + telemetry.
- The camera view is the exact frame the vision task used (what the model saw), with FOMO boxes overlaid.
- Works before a model is installed (camera view only, no boxes).
- Telemetry ~5 Hz: distance, floor, approach speed, hazard, baseline/sensor state, what audio is playing, last phrase spoken, button presses, detections, inference time, fps, free memory.

## Non-goals

- No Wi-Fi in the normal (wearable) build.
- No remote control: no tuning from the page, no triggering scans, no OTA.
- Not multi-viewer: one stream viewer at a time.
- No joining a home network (station mode).

## Anti-goals

- Debug code delaying ultrasonic warnings noticeably.
- Debug code leaking into the normal build.

## Approaches (decided by user: A)

- **A. Built-in `esp_http_server`, MJPEG stream + telemetry — chosen.** No new libraries; stream reuses the vision task's latest frame.
- B. `ESPAsyncWebServer` + WebSockets — rejected: two external libs with a history of instability with the camera on Arduino-ESP32 2.0.x; multi-viewer not needed.
- C. Snapshot polling — rejected: ~3 fps, choppier.

## Design

### Build

- New env `esp32cam-debug` in `platformio.ini`: `extends = env:esp32cam`, adds `-DTS_DEBUG_WEB=1`. All Wi-Fi/web code is behind `#if TS_DEBUG_WEB`; `pio run -e esp32cam` output is unchanged.
- `default_envs` stays `esp32cam`.

### Wi-Fi access point

- SSID `TuntunSahoer-debug`, password `tuntun123` (WPA2 needs ≥ 8 chars), IP `192.168.4.1`, max 2 clients. Values in `config.h`.
- TX power lowered to 8.5 dBm *(my call)*: the phone is close; it cuts current spikes that cause brownouts.

### Camera

- Camera init moves from `detector_ei.cpp` to a new `camera.cpp` (`cameraBegin()`, `cameraGrab()`), used by the EI detector and by the debug build. Normal build with the stub still never starts the camera.
- In the debug build without a model, the vision task grabs frames at ~10 fps so the stream works.
- With a model, the stream advances once per inference (expected ~2–5 fps) *(my call)*: it shows exactly the frames the model saw, which is the point; no extra grabs between inferences.

### Memory *(my call)*

The debug build uses the same model, camera resolution and partition table as the normal build. Wi-Fi + two httpd instances (~50–70 KB internal RAM) are made to fit by keeping httpd small (`max_open_sockets` 3 per server, small stacks) and putting all frame buffers in PSRAM. Partitions are never changed (moving them would wipe the voice clips). If a future model does not fit alongside Wi-Fi, the debug build logs the allocation failure and runs telemetry-only; that is a known limit, not something this plan solves.

### Ultrasonic timing under Wi-Fi *(my call)*

`pulseIn()` busy-waits on core 0; Wi-Fi interrupts there would stretch the measured pulse and produce wrong distances and false "fast" hazards — the very numbers this page is for. Echo timing moves to a **GPIO edge interrupt on ECHO (both edges) timestamped with `esp_timer_get_time()`**, in **both** builds: the task triggers, then blocks (not spins) up to the 25 ms timeout for the falling edge. ISR latency is microseconds (millimetres of error), core 0 is no longer busy-waiting 25 ms of every 40 ms, and the wearable build gets the same robustness. The pure distance conversion stays in `ultrasonic.cpp`.

Pass check: telemetry reports the ultrasonic cycle time (`loopMs`, max over the last second); it must stay ≤ 50 ms (40 ms target) with the stream running.

### Frame and detection sharing

- After each `esp_camera_fb_get`, the vision task copies the JPEG into a PSRAM "latest frame" buffer with a sequence number, together with that frame's detections (label, confidence, box) and the inference time, under a mutex.
- `ts::Detection` gains a normalised box (`x, y, w, h` in 0..1 of the model input) so the page can draw it; existing fields unchanged.
- The stream handler sends a frame only when the sequence number has advanced (no duplicate frames, no camera access from the web side).

### HTTP

- `esp_http_server` blocks its task while streaming, so two server instances *(standard ESP32 camera pattern)*:
  - port 80: `GET /` (page), `GET /status` (JSON telemetry);
  - port 81: `GET /stream` (multipart MJPEG).
- Server tasks pinned to **core 1** *(my call)* so core 0 stays with ultrasonic + audio; the Wi-Fi driver itself still runs on core 0 (fixed by the core).
- The page polls `/status` every 200 ms *(my call: polling instead of push — the blocking server makes push need a third instance; 5 Hz polling gives the same result)*.

### Telemetry (`/status` JSON)

```
{ "t": ms uptime,
  "dist": m (-1 = no echo), "floor": m, "speed": m/s closing, "hazard": "none|obstacle|dropoff|fast",
  "baseline": bool, "sensorFail": bool,
  "playing": "idle|camera|priority|obstacle|dropoff|fast", "lastPhrase": "orang kiri",
  "buttonMs": ms of last accepted press (0 = never),
  "model": bool, "inferMs": ms, "fps": frames/s, "frameSeq": n,
  "dets": [ { "label": "orang", "conf": 0.82, "x":0.1, "y":0.2, "w":0.1, "h":0.1 } ],
  "heap": bytes free, "psram": bytes free, "clients": n,
  "loopMs": max ultrasonic cycle ms over last second, "reset": "poweron|brownout|panic|..." }
```

- `reset` (from `esp_reset_reason()`) makes brownouts visible *(my call)*: the debug build runs on the same 5 V 2 A supply as normal; a brownout shows as `"brownout"` with a low `t` after the page reconnects. No separate stress test.
- `HazardStatus` gains `speedMps` (already computed internally) so speed tuning is visible.
- Shared state grows: floor, speed, baseline, sensorFail atomics (ultrasonic task); last phrase + now playing (audio); last button ms (vision).

### Page

- One HTML file with inline CSS/JS, embedded in firmware as a string; mobile-first, dark.
- Top: camera stream (`<img src=":81/stream">`) with a `<canvas>` overlay drawing boxes + label/confidence. The model sees a centre-square crop of the 320×240 frame; the overlay draws that crop outline and maps boxes into it.
- Below: big distance number, hazard badge (colour per hazard), floor, speed, baseline/sensor state, now playing + last phrase, detections list, inference ms / fps, memory, a 10 s distance sparkline with floor-band and 1.5 m obstacle lines.
- Shows "disconnected" when `/status` fails; auto-reconnects the stream.

### Testing

- Host tests: `HazardStatus.speedMps` (fast test asserts ≈3 m/s), status JSON builder as a pure function in `ts_core` (`buildStatusJson(const Telemetry&, char*, size_t)`) with tests for field values, no-echo, empty and full detection lists, and buffer-too-small.
- Host test for the echo-to-distance conversion (`echoUsToMeters`, moved to `ts_core`).
- Device: `pio run -e esp32cam` and `-e esp32cam-debug` both build; manual phone check including `loopMs ≤ 50` with the stream open.

## Left to the builder

- Page styling details, sparkline drawing, JSON buffer size, stream frame boundary string, mutex type.
