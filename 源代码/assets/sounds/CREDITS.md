# 乒乓球击球 / 落台音效来源

当前游戏使用的 `bounce.wav`、`hit_light.wav`、`hit_mid.wav`、`hit_heavy.wav` 来自 SoundDino 的 Ping Pong 音效页：

- 页面：https://sounddino.com/en/effects/ping-pong/
- 页面标注：Free / Royalty-Free / No Signup / No Attribution / No Copyright
- 具体素材：
  - `bounce.wav` ← `Ping pong ball bounce`（`/mp3/34/ping-pong-ball-bounce.mp3`）中的第一次落台
  - `hit_light.wav`、`hit_mid.wav`、`hit_heavy.wav` ← `Table tennis sound effects pack`（`/mp3/37/table-tennis-sound-effects-pack.mp3`）中的三次球拍击球

处理方式：切片、淡入淡出、音量归一化、转成 22050Hz 单声道 16 位 WAV；生成脚本为 `工具脚本/extract_free_sfx.py`。

`ui.wav`、`round.wav`、`gong.wav`、`item.wav`、`cue_norm.wav`、`cue_sweet.wav` 为本地合成的鸟鸣风格高频短促提示音（2.4~6.6kHz 啁啾，约 0.03~0.19 秒），不依赖外部素材；生成脚本为 `工具脚本/gen_prompt_sfx.py`。