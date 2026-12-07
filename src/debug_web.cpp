#include "debug_web.h"

#include "config.h"

#if TS_DEBUG_WEB

#include <Arduino.h>
#include <WiFi.h>
#include <esp_http_server.h>
#include <esp_system.h>

#include "audio.h"
#include "camera.h"
#include "debug_page.h"
#include "detector.h"
#include "frame_share.h"
#include "raw_log.h"
#include "shared_state.h"
#include "telemetry.h"

namespace {

const char* resetName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "poweron";
    case ESP_RST_EXT: return "external";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_DEEPSLEEP: return "deepsleep";
    case ESP_RST_BROWNOUT: return "brownout";
    default: return "unknown";
  }
}

esp_err_t pageHandler(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, kDebugPage, HTTPD_RESP_USE_STRLEN);
}

esp_err_t statusHandler(httpd_req_t* req) {
  static ts::Telemetry t;   // only the port-80 server task uses these
  static char json[2048];
  t = ts::Telemetry{};
  t.t = millis();
  t.dist = g_distanceM.load();
  t.floor = g_floorM.load();
  t.speed = g_speedMps.load();
  t.hazard = (ts::Hazard)g_hazard.load();
  t.baseline = g_baselineReady.load();
  t.sensorFail = g_sensorFailed.load();
  t.playing = audioNowPlaying();
  audioLastPhrase(t.lastPhrase, sizeof t.lastPhrase);
  t.buttonMs = g_buttonMs.load();
  t.model = detectorHasModel();
  frameDetections(t);
  t.heap = ESP.getFreeHeap();
  t.psram = ESP.getFreePsram();
  t.clients = WiFi.softAPgetStationNum();
  t.loopMs = g_loopMaxMs.load();
  t.reset = resetName(esp_reset_reason());

  size_t n = ts::buildStatusJson(t, json, sizeof json);
  if (n == 0) return httpd_resp_send_500(req);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, json, n);
}

// GET /raw?after=N -> {"next":M,"s":[[idx,t,widthUs,edges,rises,rawCm,filtCm,floorCm,speedCms,hazard,playing],...]}
esp_err_t rawHandler(httpd_req_t* req) {
  static RawSample samples[120];
  static char out[120 * 64 + 64];
  uint32_t after = 0;
  char q[32], v[16];
  if (httpd_req_get_url_query_str(req, q, sizeof q) == ESP_OK && httpd_query_key_value(q, "after", v, sizeof v) == ESP_OK)
    after = strtoul(v, nullptr, 10);
  size_t n = rawLogSince(after, samples, 120);
  size_t pos = 0;
  uint32_t next = n ? samples[n - 1].idx : after;
  pos += snprintf(out + pos, sizeof out - pos, "{\"next\":%lu,\"s\":[", (unsigned long)next);
  for (size_t i = 0; i < n && pos < sizeof out - 80; i++) {
    const RawSample& r = samples[i];
    pos += snprintf(out + pos, sizeof out - pos, "%s[%lu,%lu,%lu,%u,%u,%d,%d,%d,%d,%u,%u]", i ? "," : "",
                    (unsigned long)r.idx, (unsigned long)r.t, (unsigned long)r.widthUs, r.edges, r.rises, r.rawCm,
                    r.filtCm, r.floorCm, r.speedCms, r.hazard, r.playing);
  }
  pos += snprintf(out + pos, sizeof out - pos, "]}");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, out, pos);
}

// GET /capture -> the latest camera frame as JPEG (full 320x240; Edge Impulse "Fit shortest axis"
// crops it the same way the device does). Used by the page's "save photo" buttons.
esp_err_t captureHandler(httpd_req_t* req) {
  static uint8_t* buf = nullptr;
  if (!buf) buf = (uint8_t*)ps_malloc(kFrameMaxJpeg);
  size_t len = 0;
  uint32_t seq = 0;
  if (!buf || !frameCopyLatest(0, buf, kFrameMaxJpeg, &len, &seq, pdMS_TO_TICKS(1500))) {
    httpd_resp_set_status(req, "503 Service Unavailable");
    return httpd_resp_send(req, "no camera frame", HTTPD_RESP_USE_STRLEN);
  }
  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, (const char*)buf, len);
}

esp_err_t sendPart(httpd_req_t* req, const uint8_t* jpg, size_t len) {
  char head[96];
  int hn = snprintf(head, sizeof head, "\r\n--tsframe\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                    (unsigned)len);
  esp_err_t err = httpd_resp_send_chunk(req, head, hn);
  if (err == ESP_OK) err = httpd_resp_send_chunk(req, (const char*)jpg, len);
  return err;
}

esp_err_t streamHandler(httpd_req_t* req) {
  static uint8_t* buf = nullptr;  // one stream at a time (port-81 server has one task)
  if (!buf) buf = (uint8_t*)ps_malloc(kFrameMaxJpeg);
  if (!cameraReady() || !buf) {
    httpd_resp_set_status(req, "503 Service Unavailable");
    return httpd_resp_send(req, "camera not running", HTTPD_RESP_USE_STRLEN);
  }
  httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=tsframe");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  uint32_t seq = 0;
  size_t len = 0;
  for (;;) {
    // Waits for a frame newer than the last one sent (never sends before the first frame exists).
    // If no new frame comes within 1 s, resend the last one: that probes the socket, so a phone that
    // left is noticed and this server is freed even when the camera has stalled.
    bool fresh = frameCopyLatest(seq, buf, kFrameMaxJpeg, &len, &seq, pdMS_TO_TICKS(1000));
    if (!fresh && len == 0) {
      if (httpd_resp_send_chunk(req, "\r\n", 2) != ESP_OK) return ESP_FAIL;
      continue;
    }
    if (sendPart(req, buf, len) != ESP_OK) return ESP_FAIL;  // phone went away: close the socket now
  }
}

httpd_handle_t startServer(uint16_t port, uint16_t ctrlPort) {
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.server_port = port;
  c.ctrl_port = ctrlPort;
  c.core_id = 1;  // keep core 0 for ultrasonic + audio
  c.max_open_sockets = 3;
  c.lru_purge_enable = true;
  c.stack_size = 6144;
  httpd_handle_t h = nullptr;
  if (httpd_start(&h, &c) != ESP_OK) {
    Serial.printf("http server on port %u failed\n", port);
    return nullptr;
  }
  return h;
}

}  // namespace

void debugWebBegin() {
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(DEBUG_AP_SSID, DEBUG_AP_PASS, DEBUG_AP_CHANNEL, 0, DEBUG_AP_MAX_CLIENTS)) {
    Serial.println("debug AP failed to start");
    return;
  }
  WiFi.setTxPower(WIFI_POWER_8_5dBm);  // phone is close; lowers current spikes (brownouts)

  if (httpd_handle_t web = startServer(80, 32768)) {
    httpd_uri_t page = {"/", HTTP_GET, pageHandler, nullptr};
    httpd_uri_t status = {"/status", HTTP_GET, statusHandler, nullptr};
    httpd_register_uri_handler(web, &page);
    httpd_register_uri_handler(web, &status);
    httpd_uri_t raw = {"/raw", HTTP_GET, rawHandler, nullptr};
    httpd_register_uri_handler(web, &raw);
    httpd_uri_t capture = {"/capture", HTTP_GET, captureHandler, nullptr};
    httpd_register_uri_handler(web, &capture);
  }
  if (httpd_handle_t cam = startServer(81, 32769)) {
    httpd_uri_t stream = {"/stream", HTTP_GET, streamHandler, nullptr};
    httpd_register_uri_handler(cam, &stream);
  }
  Serial.printf("debug UI: join %s / %s, open http://%s\n", DEBUG_AP_SSID, DEBUG_AP_PASS,
                WiFi.softAPIP().toString().c_str());
}

#else

void debugWebBegin() {}

#endif
