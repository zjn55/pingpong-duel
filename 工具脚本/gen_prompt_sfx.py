# -*- coding: utf-8 -*-
"""
生成短促、高频的提示音效（菜单点击、开局、道具、赛末）。

全部为本地合成的干净单音 / 双音，输出 16 位 PCM / 单声道 / 22050Hz WAV，
覆盖：round.wav、gong.wav、item.wav、cue_norm.wav、cue_sweet.wav。

用法：python 工具脚本/gen_prompt_sfx.py
"""
import math
import os
import struct
import wave

RATE = 22050
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "源代码", "assets", "sounds")


def write_wav(name, samples):
    out = []
    for v in samples:
        if v > 0.999:
            v = 0.999
        elif v < -0.999:
            v = -0.999
        out.append(int(round(v * 32000.0)))
    raw = struct.pack("<%dh" % len(out), *out)
    path = os.path.join(OUT_DIR, name)
    w = wave.open(path, "wb")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(RATE)
    w.writeframes(raw)
    w.close()
    print("%-14s %5d 采样  %.3f 秒" % (name, len(samples), len(samples) / float(RATE)))


def blip(parts):
    """parts: [(freq_hz, dur_ms, decay_ms, amp, sweep_to_hz), ...] 顺序拼接。"""
    out = []
    for freq, dur_ms, decay_ms, amp, sweep_to in parts:
        n = int(RATE * dur_ms / 1000.0)
        f0 = float(freq)
        f1 = float(sweep_to) if sweep_to else f0
        tau = max(0.001, decay_ms / 1000.0)
        phase = 0.0
        seg = []
        for i in range(n):
            t = i / float(RATE)
            f = f0 + (f1 - f0) * (i / float(max(1, n - 1)))
            # 相位累加，避免扫频时出现相位跳变
            phase += 2.0 * math.pi * f / RATE
            env = math.exp(-t / tau)
            # 基频 + 少量二次谐波：高频、清亮、不拖尾
            v = (math.sin(phase) + 0.22 * math.sin(2.0 * phase)) * env * amp
            seg.append(v)
        # 起止各 1ms 淡入淡出，去掉咔哒声
        fi = max(1, int(RATE * 0.001))
        for i in range(min(fi, len(seg))):
            seg[i] *= i / float(fi)
        for i in range(min(fi, len(seg))):
            seg[-1 - i] *= i / float(fi)
        out.extend(seg)
    m = max(abs(v) for v in out) or 1.0
    return [v * 0.92 / m for v in out]


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    # 菜单点击 / 开局 / 得分提示：约 55ms 的高频「叮」
    write_wav("round.wav", blip([(2100, 55, 10, 1.0, 0)]))
    # 赛末：两个很短的高频音，约 0.15s（替代原来的长锣声）
    write_wav("gong.wav", blip([
        (1568, 65, 16, 0.95, 0),
        (2093, 85, 18, 1.0, 0),
    ]))
    # 道具：三连快速上滑高音，约 0.09s
    write_wav("item.wav", blip([
        (1700, 28, 8, 0.85, 0),
        (2250, 28, 8, 0.92, 0),
        (3000, 34, 9, 1.0, 0),
    ]))
    # 击球时机普通：极短高频「嗒」
    write_wav("cue_norm.wav", blip([(2300, 42, 8, 1.0, 0)]))
    # 击球时机甜区：更亮的高频「叮」
    write_wav("cue_sweet.wav", blip([
        (2700, 45, 9, 0.95, 0),
        (3400, 55, 10, 1.0, 0),
    ]))


if __name__ == "__main__":
    main()