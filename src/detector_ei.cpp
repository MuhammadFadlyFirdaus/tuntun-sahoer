// Edge Impulse FOMO detector. Compiled only when the exported Arduino library is in lib/.
#if __has_include(<tuntun-sahoer_inferencing.h>)
#include <tuntun-sahoer_inferencing.h>

#include <Arduino.h>
#include <esp_camera.h>
#include <img_converters.h>
#include <string.h>

#include "camera_pins.h"
#include "detector.h"

#if !defined(EI_CLASSIFIER_OBJECT_DETECTION) || EI_CLASSIFIER_OBJECT_DETECTION != 1
#error "Tuntun Sahoer expects an Edge Impulse object detection (FOMO) model"
#endif

namespace {

constexpr int kCamW = 320;  // FRAMESIZE_QVGA
constexpr int kCamH = 240;
constexpr int kInW = EI_CLASSIFIER_INPUT_WIDTH;
constexpr int kInH = EI_CLASSIFIER_INPUT_HEIGHT;

uint8_t* gFrame = nullptr;  // kCamW * kCamH * 3, BGR from fmt2rgb888
uint8_t* gInput = nullptr;  // kInW * kInH * 3, RGB, model input size
bool gReady = false;

int getData(size_t offset, size_t length, float* out) {
  for (size_t i = 0; i < length; i++) {
    const uint8_t* p = gInput + (offset + i) * 3;
    out[i] = (float)((p[0] << 16) | (p[1] << 8) | p[2]);
  }
  return 0;
}

bool labelFromString(const char* s, ts::Label* out) {
  if (strcmp(s, "tangga") == 0) *out = ts::Label::Tangga;
  else if (strcmp(s, "orang") == 0) *out = ts::Label::Orang;
  else if (strcmp(s, "obstacle") == 0) *out = ts::Label::Obstacle;
  else return false;
  return true;
}

// Centre-crop the camera frame to a square and nearest-neighbour resize to the model input (BGR -> RGB).
void cropResize() {
  const int side = kCamH;
  const int x0 = (kCamW - side) / 2;
  for (int y = 0; y < kInH; y++) {
    int sy = y * side / kInH;
    for (int x = 0; x < kInW; x++) {
      int sx = x0 + x * side / kInW;
      const uint8_t* s = gFrame + (sy * kCamW + sx) * 3;
      uint8_t* d = gInput + (y * kInW + x) * 3;
      d[0] = s[2];
      d[1] = s[1];
      d[2] = s[0];
    }
  }
}

}  // namespace

bool detectorBegin() {
  camera_config_t c = {};
  c.pin_pwdn = CAM_PIN_PWDN;
  c.pin_reset = CAM_PIN_RESET;
  c.pin_xclk = CAM_PIN_XCLK;
  c.pin_sccb_sda = CAM_PIN_SIOD;
  c.pin_sccb_scl = CAM_PIN_SIOC;
  c.pin_d7 = CAM_PIN_D7;
  c.pin_d6 = CAM_PIN_D6;
  c.pin_d5 = CAM_PIN_D5;
  c.pin_d4 = CAM_PIN_D4;
  c.pin_d3 = CAM_PIN_D3;
  c.pin_d2 = CAM_PIN_D2;
  c.pin_d1 = CAM_PIN_D1;
  c.pin_d0 = CAM_PIN_D0;
  c.pin_vsync = CAM_PIN_VSYNC;
  c.pin_href = CAM_PIN_HREF;
  c.pin_pclk = CAM_PIN_PCLK;
  c.xclk_freq_hz = 20000000;
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_QVGA;
  c.jpeg_quality = 12;
  c.fb_count = 1;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;

  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("camera init failed: 0x%x\n", err);
    return false;
  }
  gFrame = (uint8_t*)ps_malloc(kCamW * kCamH * 3);
  gInput = (uint8_t*)ps_malloc(kInW * kInH * 3);
  if (!gFrame || !gInput) {
    Serial.println("PSRAM allocation failed (is PSRAM enabled?)");
    return false;
  }
  gReady = true;
  Serial.printf("model ready: %dx%d FOMO, %d labels\n", kInW, kInH, (int)EI_CLASSIFIER_LABEL_COUNT);
  return true;
}

bool detectorHasModel() { return gReady; }

bool detect(ts::Detection* out, size_t max, size_t* n) {
  *n = 0;
  if (!gReady) return false;
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) return false;
  bool ok = fb->width == kCamW && fb->height == kCamH && fmt2rgb888(fb->buf, fb->len, PIXFORMAT_JPEG, gFrame);
  esp_camera_fb_return(fb);
  if (!ok) return false;
  cropResize();

  signal_t signal;
  signal.total_length = kInW * kInH;
  signal.get_data = &getData;
  ei_impulse_result_t result = {};
  if (run_classifier(&signal, &result, false) != EI_IMPULSE_OK) return false;

  for (size_t i = 0; i < result.bounding_boxes_count && *n < max; i++) {
    const ei_impulse_result_bounding_box_t& bb = result.bounding_boxes[i];
    if (bb.value <= 0.0f) continue;
    ts::Label label;
    if (!labelFromString(bb.label, &label)) continue;
    out[*n] = ts::Detection{label, bb.value, (bb.x + bb.width / 2.0f) / kInW};
    (*n)++;
  }
  return true;
}

#endif
