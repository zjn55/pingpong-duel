# -*- coding: utf-8 -*-
"""
从真实乒乓球录音里切出干净的单次击球 / 落台声音，做淡入淡出、归一化并转成游戏用的
16 位 PCM / 单声道 / 22050Hz WAV。

用法：
  python 工具脚本/extract_ref_sfx.py <参考音频.wav>
说明：参考音频需先转成 44100Hz 单声道 WAV（可用 ffmpeg 转换）。
本脚本只是从参考录音中挑选单次事件做切片，不是重新合成音色。
"""
import math
import os
import struct
import sys
import wave

RATE_IN = 44100
RATE_OUT = 22050
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "源代码", "assets", "sounds")

# 参考录音里挑出来的干净事件（秒, 目标峰值, 说明）
PICKS = [
    ("bounce.wav",    1.127, 0.85, "球落木台：主频约 1.46kHz，短促空脆"),
    ("hit_light.wav", 20.609, 0.72, "轻击球拍：主频约 1.00kHz，薄而短"),
    ("hit_mid.wav",   1.728, 0.88, "中击球拍：主频约 0.87kHz"),
    ("hit_heavy.wav", 21.280, 0.97, "重击球拍：主频约 0.87kHz，更厚更响"),
]


def read_wav(path):
    w = wave.open(path, "rb")
    ch = w.getnchannels()
    sr = w.getframerate()
    n = w.getnframes()
    raw = w.readframes(n)
    w.close()
    if isinstance(raw, bytes):
        data = struct.unpack("<%dh" % (len(raw) // 2), raw)
    else:
        data = list(raw)
    x = [v / 32768.0 for v in data]
    if ch > 1:
        x = [sum(x[i:i + ch]) / ch for i in range(0, len(x), ch)]
    return x, sr


def write_wav(path, samples):
    out = []
    for v in samples:
        if v > 0.999:
            v = 0.999
        elif v < -0.999:
            v = -0.999
        out.append(int(round(v * 32000.0)))
    raw = struct.pack("<%dh" % len(out), *out)
    w = wave.open(path, "wb")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(RATE_OUT)
    w.writeframes(raw)
    w.close()
    print("%-14s %6d 采样  %.3f 秒" % (os.path.basename(path), len(samples), len(samples) / float(RATE_OUT)))


def resample_half(x):
    """44100 -> 22050：两采样平均，随后按 22050 输出。"""
    out = []
    for i in range(0, len(x) - 1, 2):
        out.append((x[i] + x[i + 1]) * 0.5)
    return out


def rms_at(x, center, half):
    a = max(0, center - half)
    b = min(len(x), center + half)
    if b <= a:
        return 0.0
    s = 0.0
    for v in x[a:b]:
        s += v * v
    return math.sqrt(s / (b - a))


def extract_event(x, t, sr, peak_target):
    n = len(x)
    center = int(t * sr)
    # 在 ±35ms 内找真实波形峰值
    a = max(0, center - int(sr * 0.035))
    b = min(n, center + int(sr * 0.035))
    pk_i = max(range(a, b), key=lambda i: abs(x[i]))
    win = max(1, int(sr * 0.001))
    # 用 1ms RMS 包络衡量响度，比单采样峰值更抗噪
    pk_rms = max(rms_at(x, i, win) for i in range(a, b, win)) or 0.01

    # 起点：从峰值往前找，直到 1ms RMS 跌到包络峰值的 10% 以下（约 -20dB，最多往前 35ms）
    floor = max(pk_rms * 0.10, 0.001)
    start = pk_i
    limit = max(0, pk_i - int(sr * 0.035))
    while start > limit and rms_at(x, start, win) > floor:
        start -= win
    start = max(0, start - int(sr * 0.002))

    # 终点：从峰值往后找，直到连续 5ms 都低于包络峰值的 7%（最多往后 110ms）
    end = pk_i
    stop = min(n, pk_i + int(sr * 0.110))
    quiet_run = 0
    need_quiet = int(sr * 0.005)
    i = pk_i
    end_thresh = max(pk_rms * 0.07, 0.0008)
    while i < stop:
        if rms_at(x, i, win) < end_thresh:
            quiet_run += win
            if quiet_run >= need_quiet:
                end = i
                break
        else:
            quiet_run = 0
        i += win
    else:
        end = stop
    end = min(n, end + int(sr * 0.005))

    seg = list(x[start:end])
    # 淡入 1.5ms，淡出 12ms，避免切片边缘出现“咔哒”
    fi = max(1, int(sr * 0.0015))
    fo = max(1, int(sr * 0.012))
    for i in range(min(fi, len(seg))):
        seg[i] *= i / float(fi)
    for i in range(min(fo, len(seg))):
        seg[-1 - i] *= i / float(fo)

    seg = resample_half(seg)               # 44100 -> 22050
    m = max(abs(v) for v in seg) or 1.0
    k = peak_target / m
    return [v * k for v in seg]


def main():
    if len(sys.argv) < 2:
        print("用法：python 工具脚本/extract_ref_sfx.py <参考音频.wav>")
        return
    ref, sr = read_wav(sys.argv[1])
    if sr != RATE_IN:
        print("参考音频应为 %d Hz，实际 %d Hz" % (RATE_IN, sr))
        return
    os.makedirs(OUT_DIR, exist_ok=True)
    mid = None
    for name, t, peak, desc in PICKS:
        seg = extract_event(ref, t, sr, peak)
        write_wav(os.path.join(OUT_DIR, name), seg)
        if name == "hit_mid.wav":
            mid = seg
    if mid is not None:
        write_wav(os.path.join(OUT_DIR, "hit.wav"), mid)


if __name__ == "__main__":
    main()