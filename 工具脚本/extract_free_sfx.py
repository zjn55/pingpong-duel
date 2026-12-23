# -*- coding: utf-8 -*-
"""
从免费音效素材里切出游戏用的乒乓球 / 球拍单次声音。

素材来源：SoundDino（https://sounddino.com/en/effects/ping-pong/）
页面明确标注 Free / Royalty-Free / No Signup / No Attribution / No Copyright。
本脚本只是在本地对下载的 mp3（先用 ffmpeg 转成 44.1kHz 单声道 wav）做切片、
淡入淡出和音量归一化，输出 16 位 PCM / 单声道 / 22050Hz WAV。

用法：
  python 工具脚本/extract_free_sfx.py <存放源 wav 的目录>
目录里需要：
  ball_bounce_8s.wav   ← 对应 sounddino: /mp3/34/ping-pong-ball-bounce.mp3
  pack_25s.wav         ← 对应 sounddino: /mp3/37/table-tennis-sound-effects-pack.mp3
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract_ref_sfx as ref

# (输出文件, 源文件, 事件时间秒, 归一化峰值)
PICKS = [
    ("bounce.wav",    "ball_bounce_8s.wav", 0.07, 0.85),
    ("hit_light.wav", "pack_25s.wav",       1.48, 0.72),
    ("hit_mid.wav",   "pack_25s.wav",       0.40, 0.88),
    ("hit_heavy.wav", "pack_25s.wav",       7.54, 0.97),
]


def main():
    if len(sys.argv) < 2:
        print("用法：python 工具脚本/extract_free_sfx.py <源 wav 目录>")
        return
    src_dir = sys.argv[1]
    cache = {}
    os.makedirs(ref.OUT_DIR, exist_ok=True)
    mid = None
    for out_name, src_name, t, peak in PICKS:
        if src_name not in cache:
            cache[src_name] = ref.read_wav(os.path.join(src_dir, src_name))
        x, sr = cache[src_name]
        seg = ref.extract_event(x, t, sr, peak)
        ref.write_wav(os.path.join(ref.OUT_DIR, out_name), seg)
        if out_name == "hit_mid.wav":
            mid = seg
    if mid is not None:
        ref.write_wav(os.path.join(ref.OUT_DIR, "hit.wav"), mid)


if __name__ == "__main__":
    main()