# -*- coding: utf-8 -*-
"""
生成《乒乓对决》里球拍击球与球落台的真实感音效（16 位 PCM / 单声道 / 22050 Hz）。
输出：
  hit_light.wav / hit_mid.wav / hit_heavy.wav  —— 轻 / 中 / 重三种力度的球拍击球声
  hit.wav                                       —— 普通击球备用声（等同 hit_mid）
  bounce.wav                                    —— 乒乓球落在木质球台上的高频短促“嗒/乒”声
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
    """一阶高通白噪声：去低频，留下薄而脆的“啪”瞬态。"""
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


def make_paddle_hit(level):
    """level: 0=轻 1=中 2=重
    球拍击球是短促的“啪/嗒”：橡胶面 + 木板共鸣 + 极短宽带敲击声，
    不是长长的单音；轻击短而闷一点，重击更响、低频更厚、余振略长。"""
    if level == 0:
        dur = 0.060
        partials = [(880.0, 0.010, 0.55), (1720.0, 0.007, 0.30), (2950.0, 0.004, 0.15)]
        noise_amp = 0.55
        noise_tau = 0.0016
        peak = 0.72
    elif level == 1:
        dur = 0.080
        partials = [(620.0, 0.015, 0.55), (1260.0, 0.010, 0.38),
                    (2320.0, 0.006, 0.22), (165.0, 0.022, 0.22)]
        noise_amp = 0.75
        noise_tau = 0.0018
        peak = 0.88
    else:
        dur = 0.110
        partials = [(430.0, 0.024, 0.58), (920.0, 0.016, 0.42),
                    (1760.0, 0.010, 0.28), (3050.0, 0.006, 0.18),
                    (150.0, 0.030, 0.30)]
        noise_amp = 0.95
        noise_tau = 0.0022
        peak = 0.97

    n = int(RATE * dur)
    rnd = random.Random(20261223 + level * 97)
    click = highpass_noise(rnd, n)
    out = []
    for i in range(n):
        t = i / float(RATE)
        attack = 1.0 - math.exp(-t / 0.00045)
        v = 0.0
        # 极短宽带敲击（球拍胶皮/木板接触瞬间）
        v += noise_amp * click[i] * math.exp(-t / noise_tau)
        # 多个非谐泛音叠加，避免听起来像电子单音
        for f, tau, amp in partials:
            # 轻微下滑音高，模拟冲击后的阻尼
            ff = f * (1.0 - 0.04 * min(t / dur, 1.0))
            v += amp * math.sin(2.0 * math.pi * ff * t) * math.exp(-t / tau)
        out.append(v * attack)
    return normalize(out, peak)


def make_table_bounce():
    """乒乓球打在木质球台上：高频、空、脆、极短的“嗒/乒”（约 2.2~3.6kHz 为主），
    木头低频只占很小一点，衰减很快；不是低沉的“咚”。"""
    dur = 0.075
    n = int(RATE * dur)
    rnd = random.Random(20261224)
    click = highpass_noise(rnd, n)
    partials = [(2380.0, 0.011, 0.62), (3460.0, 0.006, 0.34),
                (1180.0, 0.014, 0.17), (4650.0, 0.004, 0.12)]
    out = []
    for i in range(n):
        t = i / float(RATE)
        attack = 1.0 - math.exp(-t / 0.0003)
        v = 0.55 * click[i] * math.exp(-t / 0.0013)
        for f, tau, amp in partials:
            # 落台瞬间音高轻微下掉，更像空心塑料球
            ff = f * (1.0 - 0.06 * min(t / dur, 1.0))
            v += amp * math.sin(2.0 * math.pi * ff * t) * math.exp(-t / tau)
        out.append(v * attack)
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