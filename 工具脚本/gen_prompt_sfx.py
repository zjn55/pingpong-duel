# -*- coding: utf-8 -*-
"""
生成清脆的鸟鸣风格提示音（菜单点击、开局、道具、赛末、击球时机）。

全部为本地合成的短促高频啁啾（2.4~6.6kHz，快速上滑/回落 + 快速衰减），
输出 16 位 PCM / 单声道 / 22050Hz WAV，覆盖：
  ui.wav、round.wav、gong.wav、item.wav、cue_norm.wav、cue_sweet.wav。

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


def chirp(f0, fm, f1, dur_ms, amp=1.0, gap_ms=0.0, tremolo_hz=55.0, tremolo_depth=0.10):
    """一声鸟鸣：f0 起音 → fm 中间拐点 → f1 收尾，前快后衰减，带轻微颤音。"""
    n = int(RATE * dur_ms / 1000.0)
    phase = 0.0
    out = []
    for i in range(n):
        t = i / float(RATE)
        u = i / float(max(1, n - 1))
        if u < 0.42:
            f = f0 + (fm - f0) * (u / 0.42)
        else:
            f = fm + (f1 - fm) * ((u - 0.42) / 0.58)
        phase += 2.0 * math.pi * f / RATE
        # 起音很快、随后按指数衰减，像短促的一声「啾」
        env = math.exp(-t / max(0.004, dur_ms / 1000.0 * 0.30))
        fi = max(1, int(RATE * 0.002))
        fo = max(1, int(RATE * 0.002))
        if i < fi:
            env *= i / float(fi)
        if i > n - fo:
            env *= max(0.0, (n - 1 - i) / float(fo))
        env *= 1.0 - tremolo_depth + tremolo_depth * math.sin(2.0 * math.pi * tremolo_hz * t)
        # 基频 + 少量高次谐波，清脆但不刺耳
        v = (math.sin(phase) + 0.20 * math.sin(2.0 * phase) + 0.06 * math.sin(3.0 * phase)) * env * amp
        out.append(v)
    if gap_ms > 0:
        out.extend([0.0] * int(RATE * gap_ms / 1000.0))
    return out


def render(notes):
    out = []
    for note in notes:
        out.extend(chirp(*note))
    m = max(abs(v) for v in out) or 1.0
    return [v * 0.92 / m for v in out]


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    # 菜单按钮点击：单声轻快短啾
    write_wav("ui.wav", render([
        (3200, 5200, 3800, 52),
    ]))
    # 菜单确认 / 开局 / 得分提示：两声「啾啾」
    write_wav("round.wav", render([
        (2800, 4600, 3400, 42, 0.88, 12),
        (3300, 5400, 3900, 50),
    ]))
    # 赛末：四声上行鸟鸣，约 0.18s（替代原来的长锣声）
    write_wav("gong.wav", render([
        (2600, 4200, 3200, 38, 0.85, 8),
        (3000, 5000, 3600, 38, 0.90, 8),
        (3400, 5600, 4200, 38, 0.95, 8),
        (3800, 6200, 4500, 48),
    ]))
    # 道具：两声快速上滑的亮啾，约 0.10s
    write_wav("item.wav", render([
        (2500, 5200, 3600, 42, 0.88, 8),
        (3300, 6200, 4300, 46),
    ]))
    # 击球时机普通：极短一声高频鸟啾
    write_wav("cue_norm.wav", render([
        (3600, 5000, 4000, 34),
    ]))
    # 击球时机甜区：更亮的两声啾
    write_wav("cue_sweet.wav", render([
        (3600, 5800, 4200, 38, 0.92, 8),
        (4200, 6600, 4700, 44),
    ]))


if __name__ == "__main__":
    main()