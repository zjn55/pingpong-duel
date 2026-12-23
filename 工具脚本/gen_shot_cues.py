# -*- coding: utf-8 -*-
"""生成击球甜区提示音：cue_norm.wav（进入正常窗）与 cue_sweet.wav（进入甜窗）。"""
import math
import os
import struct
import wave

OUT_DIR = r"D:\Projects\AI\乒乓对决\源代码\assets\sounds"
RATE = 44100


def write_wav(name, samples):
    path = os.path.join(OUT_DIR, name)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        frames = bytearray()
        for s in samples:
            v = max(-1.0, min(1.0, s))
            frames += struct.pack("<h", int(v * 32767))
        w.writeframes(bytes(frames))
    print(f"{name}: {len(samples) / RATE:.3f}s")


def tone(freq, dur, gain=0.4, decay=8.0):
    n = int(RATE * dur)
    out = []
    for i in range(n):
        t = i / RATE
        env = math.exp(-decay * t)
        if t < 0.006:
            env *= t / 0.006
        out.append(math.sin(2.0 * math.pi * freq * t) * gain * env)
    return out


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    write_wav("cue_norm.wav", tone(880.0, 0.085, 0.35, 28.0))
    a = tone(1174.66, 0.075, 0.42, 20.0)
    b = tone(1567.98, 0.11, 0.42, 14.0)
    write_wav("cue_sweet.wav", a + b)


if __name__ == "__main__":
    main()