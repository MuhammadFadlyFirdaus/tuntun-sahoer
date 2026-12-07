# Object Detector for the Blind (ESP32-CAM)

A wearable or handheld aid that warns about people, stairs, and obstacles using a camera, an ultrasonic sensor, and spoken or beeped audio.

> \*\*Safety:\*\* This is an extra aid, not a replacement for a cane or guide. Test it with real users before anyone relies on it.

\---

## Parts

|Part|Notes|
|-|-|
|ESP32-CAM (AI-Thinker)|With PSRAM|
|HC-SR04 ultrasonic sensor|5V version, needs a voltage divider on ECHO|
|MAX98357 I2S amplifier|Mono|
|Speaker 2W, 4-8 ohm|Use one 2-pin pair only|
|Push button|Momentary, for forced scan|
|3 x 4.7k resistors|For the ECHO voltage divider|
|470-1000 uF capacitor|Across 5V and GND near the amp|
|5V 2A power supply|A weak USB port will cause brownouts|

\---

## How it works

|Job|Handled by|Why|
|-|-|-|
|Identify human, stairs|Camera + Edge Impulse classifier|Needs recognition|
|Any obstacle within \~1.5 m|Ultrasonic|"Obstacle" is not a visual class, so distance is used instead|
|Fast-approaching object|Ultrasonic speed calculation|Camera is too slow (200-500 ms per frame)|
|Drop-off / stairs down|Ultrasonic aimed slightly downward|Fastest and most reliable warning|
|Force scan|Button|Immediate announcement on demand|

**Audio priority:** ultrasonic warnings (beeps, faster when closer) always interrupt camera announcements.

**FreeRTOS tasks:** ultrasonic and audio on core 0, camera inference on core 1.

\---

## Wiring

All grounds must be joined together.

### Power

|From|To|
|-|-|
|5V supply +|ESP32-CAM **5V**, MAX98357 **VIN**, HC-SR04 **VCC**|
|5V supply -|ESP32-CAM **GND**, MAX98357 **GND**, HC-SR04 **GND**|
|470-1000 uF capacitor|Across 5V and GND near the MAX98357 (long leg to 5V)|

### MAX98357 (audio)

|MAX98357|ESP32-CAM|
|-|-|
|BCLK|GPIO14|
|LRC|GPIO15|
|DIN|GPIO13|
|VIN|5V|
|GND|GND|
|SD|leave unconnected|
|GAIN|leave unconnected (9 dB)|
|Output + / -|the two speaker wires|

### Speaker

```
Speaker wire 1 ---- MAX98357 OUT+
Speaker wire 2 ---- MAX98357 OUT-
```

* Polarity does not matter with one speaker.
* Never connect a speaker wire to GND, 5V, or any GPIO.
* If the speaker has 4 pins, it is two speakers or two coils. Use one pair only (about 4-8 ohm between the two pins on a multimeter).
* Do not wire two 4 ohm speakers in parallel (2 ohm is too low for the amp). Series is safe.

### Ultrasonic HC-SR04

|HC-SR04|ESP32-CAM|
|-|-|
|VCC|5V|
|GND|GND|
|TRIG|GPIO2|
|ECHO|through voltage divider to GPIO12|

**ECHO voltage divider (3 x 4.7k): one on top, two in series on the bottom**

```
ECHO ---- 4.7k ----+---- GPIO12
                   |
                  4.7k
                   |
                  4.7k
                   |
                  GND
```

Output = 5V x 9.4 / (4.7 + 9.4) = **3.33V**

Only ECHO needs the divider. TRIG connects directly.

Mount the sensor tilted about 15-20 degrees downward for drop-off detection.

### Force-scan button

```
GPIO3 (U0R) ---- button ---- GND
```

* No resistor needed. The code enables the internal pull-up with `INPUT\_PULLUP`.
* Optional: put a 4.7k in series (`U0R ---- 4.7k ---- button ---- GND`). Do not use 10k in series, because the pressed voltage (about 0.6V) is too close to the LOW limit.
* For a 4-leg button, use two **diagonal** legs.
* Using GPIO3 means the Serial Monitor can print (TX, GPIO1) but cannot receive typed input.

\---

## Pin summary

|Pin|Use|
|-|-|
|GPIO2|Ultrasonic TRIG|
|GPIO3 (U0R)|Button|
|GPIO12|Ultrasonic ECHO (via divider)|
|GPIO13|MAX98357 DIN|
|GPIO14|MAX98357 BCLK|
|GPIO15|MAX98357 LRC|

Everything else is used by the camera, PSRAM, or boot.

\---

## Uploading code

1. **Unplug the button wire from GPIO3 (U0R)** and **the ECHO wire from GPIO12**.
2. Connect GPIO0 to GND, upload, then remove the GPIO0 link and press reset.
3. Reconnect the button and ECHO wires.

GPIO12 and GPIO2 are boot-strapping pins. The divider holds GPIO12 low at boot, which is correct. If the board fails to boot, disconnect the ECHO wire and retry.

\---

## Edge Impulse model

Use **image classification** (not object detection) on a **96x96 grayscale** input. This is faster and more accurate at low resolution.

|Class|Meaning|
|-|-|
|`human`|Person ahead|
|`stairs\_up`|Stairs going up|
|`stairs\_down`|Stairs going down|
|`clear`|Hallways, floors, walls, random scenes (prevents false alarms)|

Data tips:

* Collect images **with the ESP32-CAM itself**, mounted at chest height and tilted slightly down.
* 150+ images per class, in varied lighting, distances, and places.
* Many different staircases (indoor, outdoor, dark, bright, with and without rails).
* Lots of `clear` images.

Announcement rules:

* Only announce if confidence is above about 0.7 **and** it appears in 2-3 consecutive frames.
* Do not repeat the same label more often than every few seconds.

If range at 96x96 is too short, try 160x160 (about 1-2 fps).

\---

## Behavior and tuning values

|Behavior|Starting value|
|-|-|
|Ultrasonic reading interval|about 40 ms|
|Approach speed|`(d\_prev - d\_now) / dt`|
|Fast-object warning|closing faster than 1.5 m/s and closer than 2 m|
|General obstacle warning|closer than 1.5 m|
|Drop-off warning|sudden distance increase or no echo from the downward-aimed sensor|
|Button debounce|400 ms lockout|

**Force scan (button):**

* Runs inference immediately.
* Announces the top result even at lower confidence (above about 0.5).
* Says "nothing detected" if below that.
* Ignores the repeat cooldown.
* Also says the distance, for example "Person, one point two meters".
* Never blocks the ultrasonic warnings.

**Audio:** record short phrases ("person", "stairs up", "stairs down", "warning") as 16 kHz mono 16-bit WAV and store them in LittleFS. Generate beeps as sine waves in code.

\---

## Troubleshooting

|Problem|Check|
|-|-|
|Random resets or no audio|Weak power. Use 5V 2A and the capacitor near the amp|
|No sound|VIN has 5V, grounds shared, SD pin not tied to GND, speaker on OUT+/OUT- only|
|Board will not boot|Unplug ECHO (GPIO12) and TRIG (GPIO2) wires and retry|
|Upload fails|Unplug the button from GPIO3|
|Button always reads pressed|Wrong legs on a 4-leg button, rotate it 90 degrees|
|Distance readings jump|Keep ECHO wire short and away from speaker and amp wires|
|Too many false "stairs" alarms|Add more `clear` images, require more consecutive frames|

\---

## Resistor color codes

|Value|4-band|5-band|
|-|-|-|
|4.7k|yellow, violet, red, gold|yellow, violet, black, brown, brown|
|10k|brown, black, orange, gold|brown, black, black, red, brown|



