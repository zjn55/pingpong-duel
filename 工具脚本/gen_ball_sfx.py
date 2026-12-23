# -*- coding: utf-8 -*-
"""
生成《乒乓对决》里球拍击球与球落台的真实感音效（16 位 PCM / 单声道 / 22050 Hz）。
频谱参考了真实乒乓球录音（B 站 BV1gyDbYPEf8 的公开音效参考）：
  - 球拍击球：主频约 0.85~0.97kHz，频谱重心约 1.7kHz，短促干爽，20~35ms 衰减
  - 球落木台：主频约 1.45~1.55kHz，频谱重心约 1.75kHz，空脆短促，20~35ms 衰减
输出：
  hit_light.wav / hit_mid.wav / hit_heavy.wav  —— 轻 / 中 / 重三种力度的球拍击球声
  hit.wav                                       —— 普通击球备用声（等同 hit_mid）
  bounce.wav                                    —— 乒乓球落在木质球台上的“嗒/乒”声
用法：python 工具脚本/gen_ball_sfx.py
"""
import math
import os
import random
import struct
import wave

RATE = 22050
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "源代码", "assets", "sounds")


def write_wav(name, samples):
    path = os.path.normpath(os.path.join(OUT_DIR, name))
    frames = bytearray()
    for v in samples:
        if v > 0.999:
            v = 0.999
        elif v < -0.999:
            v = -0.999
        frames += struct.pack("<h", int(round(v * 32000.0)))
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(bytes(frames))
    print("%-14s %6d 采样  %.3f 秒" % (name, len(samples), len(samples) / float(RATE)))


def normalize(samples, peak):
    m = max(abs(x) for x in samples) or 1.0
    k = peak / m
    return [x * k for x in samples]


def highpass_noise(rnd, n):
    """一阶高通白噪声：去低频，留下薄而脆的“啪/嗒”瞬态。"""
    out = []
    prev_n = 0.0
    prev_o = 0.0
    for _ in range(n):
        nz = rnd.uniform(-1.0, 1.0)
        o = 0.86 * (prev_o + nz - prev_n)
        out.append(o)
        prev_n = nz
        prev_o = o
    return out


def add_room_tail(samples, rnd, delay_ms=13, gain=0.10):
    """加一点点很短的房间反射，避免干瘪的电子感；总时长只延长约 20ms。"""
    d = int(RATE * delay_ms / 1000.0)
    out = list(samples) + [0.0] * d
    for i, v in enumerate(samples):
        if i + d < len(out):
            out[i + d] += v * gain * (0.85 + 0.3 * rnd.random())
    # 再来一层更弱、更晚的反射
    d2 = int(RATE * delay_ms * 2.2 / 1000.0)
    out2 = out + [0.0] * d2
    for i, v in enumerate(out):
        if i + d2 < len(out2):
            out2[i + d2] += v * gain * 0.55
    return out2


def make_paddle_hit(level):
    """level: 0=轻 1=中 2=重
    球拍击球是短促的“啪/嗒”：橡胶面 + 木板共鸣 + 极短宽带敲击声。
    按参考录音，中档主频约 0.93kHz；轻档更薄更高，重档更厚更低、余振略长。"""
    if level == 0:
        dur = 0.062
        partials = [(1080.0, 0.008, 0.52), (1660.0, 0.006, 0.34),
                    (2450.0, 0.004, 0.22), (205.0, 0.012, 0.08)]
        noise_amp = 0.62
        noise_tau = 0.0015
        peak = 0.72
    elif level == 1:
        dur = 0.085
        partials = [(930.0, 0.013, 0.55), (1420.0, 0.009, 0.36),
                    (2140.0, 0.006, 0.30), (180.0, 0.017, 0.10)]
        noise_amp = 0.84
        noise_tau = 0.0018
        peak = 0.88
    else:
        dur = 0.115
        partials = [(820.0, 0.019, 0.55), (1260.0, 0.013, 0.40),
                    (1920.0, 0.009, 0.32), (2820.0, 0.005, 0.20),
                    (145.0, 0.025, 0.20)]
        noise_amp = 1.02
        noise_tau = 0.0022
        peak = 0.97

    n = int(RATE * dur)
    rnd = random.Random(20261223 + level * 97)
    click = highpass_noise(rnd, n)
    out = []
    for i in range(n):
        t = i / float(RATE)
        attack = 1.0 - math.exp(-t / 0.00055)
        v = noise_amp * click[i] * math.exp(-t / noise_tau)
        for f, tau, amp in partials:
            # 轻微下滑音高，模拟橡胶/木板受冲击后的阻尼
            ff = f * (1.0 - 0.045 * min(t / dur, 1.0))
            v += amp * math.sin(2.0 * math.pi * ff * t) * math.exp(-t / tau)
        out.append(v * attack)
    out = add_room_tail(out, rnd, delay_ms=12 + level, gain=0.09 + 0.02 * level)
    return normalize(out, peak)


def make_table_bounce():
    """乒乓球打在木质球台上：空、脆、短的“嗒/乒”。
    按参考录音，主频约 1.48kHz，带一点 2kHz 泛音和很弱的木头中频，衰减约 25~35ms。"""
    dur = 0.080
    n = int(RATE * dur)
    rnd = random.Random(20261224)
    click = highpass_noise(rnd, n)
    partials = [(1480.0, 0.012, 0.62), (2060.0, 0.008, 0.42),
                (1020.0, 0.011, 0.22), (3250.0, 0.004, 0.16),
                (3820.0, 0.003, 0.08)]
    out = []
    for i in range(n):
        t = i / float(RATE)
        attack = 1.0 - math.exp(-t / 0.0004)
        v = 0.42 * click[i] * math.exp(-t / 0.0015)
        for f, tau, amp in partials:
            # 落台瞬间音高轻微下掉，更像空心塑料球
            ff = f * (1.0 - 0.055 * min(t / dur, 1.0))
            v += amp * math.sin(2.0 * math.pi * ff * t) * math.exp(-t / tau)
        out.append(v * attack)
    out = add_room_tail(out, rnd, delay_ms=11, gain=0.10)
    return normalize(out, 0.86)


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    light = make_paddle_hit(0)
    mid = make_paddle_hit(1)
    heavy = make_paddle_hit(2)
    write_wav("hit_light.wav", light)
    write_wav("hit_mid.wav", mid)
    write_wav("hit_heavy.wav", heavy)
    write_wav("hit.wav", mid)
    write_wav("bounce.wav", make_table_bounce())
    print("已生成到：", os.path.normpath(OUT_DIR))


if __name__ == "__main__":
    main()