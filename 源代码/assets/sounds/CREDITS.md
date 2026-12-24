# 乒乓球击球 / 落台音效来源

当前游戏使用的 `bounce.wav`、`hit_light.wav`、`hit_mid.wav`、`hit_heavy.wav` 来自 SoundDino 的 Ping Pong 音效页：

- 页面：https://sounddino.com/en/effects/ping-pong/
- 页面标注：Free / Royalty-Free / No Signup / No Attribution / No Copyright
- 具体素材：
  - `bounce.wav` ← `Ping pong ball bounce`（`/mp3/34/ping-pong-ball-bounce.mp3`）中的第一次落台
  - `hit_light.wav`、`hit_mid.wav`、`hit_heavy.wav` ← `Table tennis sound effects pack`（`/mp3/37/table-tennis-sound-effects-pack.mp3`）中的三次球拍击球

处理方式：切片、淡入淡出、音量归一化、转成 22050Hz 单声道 16 位 WAV；生成脚本为 `工具脚本/extract_free_sfx.py`。

`ui.wav`、`item.wav` 来自 Mixkit 免费音效「Interface」页：

- 页面：https://mixkit.co/free-sound-effects/interface/
- 许可：Mixkit Sound Effects Free License（免费用于商业 / 个人项目，无需注册，无需署名）
- 具体素材：
  - `ui.wav` ← `Select click`（1109）
  - `item.wav` ← `Opening software interface`（2578）
- 预览地址格式：https://assets.mixkit.co/active_storage/sfx/<id>/<id>-preview.mp3
- 处理：裁切、尾部淡出、响度调整、转成 22050Hz 单声道 16 位 WAV；脚本为 `工具脚本/extract_ui_click.py`。

`round.wav`（开局 / 回合开始提示音）与 `gong.wav`（局末 / 整场结束音效）均直接沿用 `v2.0.0` 仓库中的原文件，不由 `extract_ui_click.py` 生成。