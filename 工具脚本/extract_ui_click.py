# -*- coding: utf-8 -*-
"""
生成菜单按钮点击声与界面提示音（全部来自 Mixkit 免费音效）。

素材来源：Mixkit 免费音效页 https://mixkit.co/free-sound-effects/interface/
Mixkit 许可：免费用于商业 / 个人项目，无需注册，无需署名。

输出（16 位 PCM / 单声道 / 22050Hz WAV，放进 源代码/assets/sounds/）：
  ui.wav          ← Select click (1109)               菜单按钮点击声
  round.wav       ← 沿用最近发布版本 v2.2.1 的两声递进提示音（不由本脚本生成）
  gong.wav        ← Page forward single chime (1107)  赛末提示
  item.wav        ← Opening software interface (2578) 道具提示

需要本机有 ffmpeg。

用法：python 工具脚本/extract_ui_click.py
"""
import os
import subprocess
import sys
import tempfile
import urllib.request

BASE = "https://assets.mixkit.co/active_storage/sfx/{0}/{0}-preview.mp3"
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "源代码", "assets", "sounds")

# (输出文件, Mixkit 素材 id, 名称, ffmpeg 输入/滤镜参数)
PICKS = [
    ("ui.wav",        1109, "Select click",                ["-t", "0.28", "-af", "afade=t=out:st=0.20:d=0.07,volume=2.0dB"]),
    ("gong.wav",      1107, "Page forward single chime",   ["-t", "0.70", "-af", "afade=t=out:st=0.52:d=0.18,volume=2.5dB"]),
    ("item.wav",      2578, "Opening software interface",  ["-t", "0.32", "-af", "afade=t=out:st=0.24:d=0.08"]),
]


def main():
    out_dir = os.path.abspath(OUT_DIR)
    os.makedirs(out_dir, exist_ok=True)
    with tempfile.TemporaryDirectory() as td:
        cache = {}
        for out_name, sid, title, args in PICKS:
            if sid not in cache:
                src = os.path.join(td, "{0}.mp3".format(sid))
                url = BASE.format(sid)
                print("下载素材：{0} {1} <- {2}".format(sid, title, url))
                urllib.request.urlretrieve(url, src)
                cache[sid] = src
            out = os.path.join(out_dir, out_name)
            cmd = ["ffmpeg", "-y", "-loglevel", "error"]
            # -ss 放在 -i 前表示从输入文件定位
            if "-ss" in args:
                k = args.index("-ss")
                cmd += ["-ss", args[k + 1], "-i", cache[sid]] + [a for j, a in enumerate(args) if j not in (k, k + 1)]
            else:
                cmd += ["-i", cache[sid]] + args
            cmd += ["-ac", "1", "-ar", "22050", "-c:a", "pcm_s16le", out]
            subprocess.run(cmd, check=True)
            print("已生成：{0}  ({1})".format(out, title))


if __name__ == "__main__":
    try:
        main()
    except Exception as e:
        print("生成失败：", e)
        sys.exit(1)