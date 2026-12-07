// Edge Impulse FOMO detector. Compiled only when the exported Arduino library is in lib/.
#if __has_include(<tuntun-sahoer_inferencing.h>)
#include <tuntun-sahoer_inferencing.h>

#include <Arduino.h>
#include <img_converters.h>
#include <string.h>

#include "camera.h"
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
  if (!cameraBegin()) return false;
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

bool detectFrame(camera_fb_t* fb, ts::Detection* out, size_t max, size_t* n, uint32_t* inferMs) {
  *n = 0;
  *inferMs = 0;
  if (!gReady || !fb) return false;
  uint32_t t0 = millis();
  if (fb->width != kCamW || fb->height != kCamH || !fmt2rgb888(fb->buf, fb->len, PIXFORMAT_JPEG, gFrame)) return false;
  cropResize();

  signal_t signal;
  signal.total_length = kInW * kInH;
  signal.get_data = &getData;
  ei_impulse_result_t result = {};
  if (run_classifier(&signal, &result, false) != EI_IMPULSE_OK) return false;
  *inferMs = millis() - t0;

  for (size_t i = 0; i < result.bounding_boxes_count && *n < max; i++) {
    const ei_impulse_result_bounding_box_t& bb = result.bounding_boxes[i];
    if (bb.value <= 0.0f) continue;
    ts::Label label;
    if (!labelFromString(bb.label, &label)) continue;
    ts::Detection d{label, bb.value, (bb.x + bb.width / 2.0f) / kInW};
    d.x = (float)bb.x / kInW;
    d.y = (float)bb.y / kInH;
    d.w = (float)bb.width / kInW;
    d.h = (float)bb.height / kInH;
    out[(*n)++] = d;
  }
  return true;
}

#endif
