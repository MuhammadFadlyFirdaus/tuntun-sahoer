#pragma once
// OV2640 on the AI-Thinker ESP32-CAM: JPEG QVGA (320x240), frame buffer in PSRAM.
#include <esp_camera.h>

bool cameraBegin();  // idempotent; false if the camera could not be started
bool cameraReady();
camera_fb_t* cameraGrab();  // nullptr if not ready or capture failed
void cameraRelease(camera_fb_t* fb);
