# -*- coding: utf-8 -*-
"""
从免费音效素材里切出游戏用的乒乓球 / 球拍单次声音，并收紧成「短促、高频」的脆响。

素材来源：SoundDino（https://sounddino.com/en/effects/ping-pong/）
页面明确标注 Free / Royalty-Free / No Signup / No Attribution / No Copyright。
本脚本在本地对下载的 mp3（先用 ffmpeg 转成 44.1kHz 单声道 wav）做切片、
升调（加快播放速度）、截短尾音、指数衰减、归一化，输出 16 位 PCM / 单声道 / 22050Hz WAV。

用法：
  python 工具脚本/extract_free_sfx.py <存放源 wav 的目录>
目录里需要：
  ball_bounce_8s.wav   ← 对应 sounddino: /mp3/34/ping-pong-ball-bounce.mp3
  pack_25s.wav         ← 对应 sounddino: /mp3/37/table-tennis-sound-effects-pack.mp3
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract_ref_sfx as ref

# (输出文件, 源文件, 事件时间秒, 归一化峰值, 升调倍数, 最长时长ms, 尾音衰减时间常数ms)
# 升调倍数 = 播放速度倍数：既把音高抬高，又把波形压短；再截到最长时长并强制指数衰减，
# 让每次击球 / 落台都只是一声短促的「啪 / 嗒」，不再带长尾音。
PICKS = [
    ("bounce.wav",    "ball_bounce_8s.wav", 0.07, 0.85, 1.55, 18, 5.5),
    ("hit_light.wav", "pack_25s.wav",       1.48, 0.72, 1.65, 17, 5.0),
    ("hit_mid.wav",   "pack_25s.wav",       0.40, 0.88, 1.50, 20, 6.0),
    ("hit_heavy.wav", "pack_25s.wav",       7.54, 0.97, 1.35, 24, 7.5),
]


def tighten(seg, sr, pitch, max_ms, tau_ms):
    """加快播放（升调 + 缩短）、截断到 max_ms、指数衰减并归一化。"""
    limit = min(len(seg), max(1, int(sr * max_ms / 1000.0)))
    tau = max(0.001, tau_ms / 1000.0)
    out = []
    for i in range(limit):
        src = i * pitch
        i0 = int(src)
        if i0 >= len(seg):
            break
        i1 = min(i0 + 1, len(seg) - 1)
        t = src - i0
        v = seg[i0] * (1.0 - t) + seg[i1] * t
        out.append(v * math.exp(-(i / float(sr)) / tau))
    if not out:
        return seg
    fo = max(1, min(len(out), int(sr * 0.0015)))
    for i in range(fo):
        out[-1 - i] *= i / float(fo)
    m = max(abs(v) for v in out) or 1.0
    return out


def main():
    if len(sys.argv) < 2:
        print("用法：python 工具脚本/extract_free_sfx.py <源 wav 目录>")
        return
    src_dir = sys.argv[1]
    cache = {}
    os.makedirs(ref.OUT_DIR, exist_ok=True)
    mid = None
    for out_name, src_name, t, peak, pitch, max_ms, tau_ms in PICKS:
        if src_name not in cache:
            cache[src_name] = ref.read_wav(os.path.join(src_dir, src_name))
        x, sr = cache[src_name]
        seg = ref.extract_event(x, t, sr, peak)
        seg = tighten(seg, ref.RATE_OUT, pitch, max_ms, tau_ms)
        m = max(abs(v) for v in seg) or 1.0
        seg = [v * peak / m for v in seg]
        ref.write_wav(os.path.join(ref.OUT_DIR, out_name), seg)
        if out_name == "hit_mid.wav":
            mid = seg
    if mid is not None:
        ref.write_wav(os.path.join(ref.OUT_DIR, "hit.wav"), mid)


if __name__ == "__main__":
    main()