#pragma once
// Web debugger (debug build only): Wi-Fi AP + page with camera stream and telemetry.
// No-op unless built with -DTS_DEBUG_WEB=1 (pio run -e esp32cam-debug).
void debugWebBegin();
