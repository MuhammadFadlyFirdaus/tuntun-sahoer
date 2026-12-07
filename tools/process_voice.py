#!/usr/bin/env python3
"""Make voice clips loud and clear on a small speaker.

Usage: process_voice.py IN.wav OUT.wav

- high-pass at ~300 Hz (a 2 W speaker can't reproduce lower, it only wastes headroom)
- soft limiter (tanh) with gain chosen so speech RMS reaches TARGET_RMS_DBFS
- peak normalised to -1 dBFS
- writes a plain 44-byte-header 16 kHz mono 16-bit WAV
"""
import math
import struct
import sys
import wave

TARGET_RMS_DBFS = -10.0
HIGHPASS_HZ = 300.0
PEAK_DBFS = -1.0


def read(path):
    with wave.open(path, "rb") as w:
        assert w.getnchannels() == 1 and w.getsampwidth() == 2, path
        rate = w.getframerate()
        raw = w.readframes(w.getnframes())
    return rate, [s / 32768.0 for s in struct.unpack("<%dh" % (len(raw) // 2), raw)]


def highpass(x, rate, fc):
    rc = 1.0 / (2 * math.pi * fc)
    a = rc / (rc + 1.0 / rate)
    y, prev_x, prev_y = [], 0.0, 0.0
    for s in x:
        prev_y = a * (prev_y + s - prev_x)
        prev_x = s
        y.append(prev_y)
    return y


def rms_db(x):
    r = math.sqrt(sum(s * s for s in x) / max(1, len(x)))
    return 20 * math.log10(max(r, 1e-9))


def limit(x, k):
    t = math.tanh(k)
    return [math.tanh(k * s) / t for s in x]


def main(src, dst):
    rate, x = read(src)
    x = highpass(x, rate, HIGHPASS_HZ)
    peak = max(abs(s) for s in x) or 1.0
    x = [s / peak for s in x]
    # Raise drive until speech RMS reaches the target (soft-limited, so peaks stay bounded).
    k = 1.0
    y = limit(x, k)
    while rms_db(y) < TARGET_RMS_DBFS and k < 8.0:
        k *= 1.15
        y = limit(x, k)
    g = 10 ** (PEAK_DBFS / 20) / (max(abs(s) for s in y) or 1.0)
    out = struct.pack("<%dh" % len(y), *(max(-32768, min(32767, int(round(s * g * 32767)))) for s in y))
    with wave.open(dst, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(out)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
