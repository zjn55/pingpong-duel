Add-Type -AssemblyName System.Drawing

$outDir = "D:\Projects\AI\乒乓对决\源代码\assets\ui"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

# 用系统黑体渲染白字黑底的小图，程序里用加色混合贴到屏幕上
# -Alpha：额外把「黑底」写成 alpha=0、笔画写成 alpha=255（边缘按灰度渐变），
#         这样这张字就能用普通 alpha 混合画成「不透明彩色笔画」，
#         不会被加色混合糊到亮背景里（相持数字压在火焰上必须这么画）。
function New-UiText {
    param([string]$Text, [string]$File, [int]$FontSize = 56, [int]$Pad = 4, [switch]$Alpha)

    $font = New-Object System.Drawing.Font("SimHei", $FontSize, [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)
    $probe = New-Object System.Drawing.Bitmap(1, 1)
    $g0 = [System.Drawing.Graphics]::FromImage($probe)
    $size = $g0.MeasureString($Text, $font, 4000, [System.Drawing.StringFormat]::GenericTypographic)
    $g0.Dispose()
    $probe.Dispose()

    $w = [int][Math]::Ceiling($size.Width) + $Pad * 2
    $h = [int][Math]::Ceiling($size.Height) + 8
    $bmp = New-Object System.Drawing.Bitmap($w, $h)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::Black)
    $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
    $g.DrawString($Text, $font, [System.Drawing.Brushes]::White, $Pad, 4, [System.Drawing.StringFormat]::GenericTypographic)
    $g.Dispose()

    if ($Alpha) {
        for ($y = 0; $y -lt $h; $y++) {
            for ($x = 0; $x -lt $w; $x++) {
                $c = $bmp.GetPixel($x, $y)
                $lum = $c.R
                if ($c.G -gt $lum) { $lum = $c.G }
                if ($c.B -gt $lum) { $lum = $c.B }
                # RGB 保留原样（笔画是白、背景是黑）：加色混合的老画法靠「黑=无」，
                # 背景一旦写成白色，就会变成一块白方块。只额外补 alpha。
                $bmp.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($lum, $c.R, $c.G, $c.B))
            }
        }
    }

    $bmp.Save("$outDir\$File", [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    $font.Dispose()
    Write-Output ("{0} -> {1}x{2}" -f $File, $w, $h)
}

New-UiText "我方"     "you.png"
New-UiText "对方"     "ai.png"
New-UiText "我方发球" "serveYou.png" 56 4 -Alpha
New-UiText "对方发球" "serveAI.png" 56 4 -Alpha
New-UiText "我方得分" "pointYou.png" 56 4 -Alpha
New-UiText "对方得分" "pointAI.png" 56 4 -Alpha
New-UiText "回合准备" "ready.png"
New-UiText "我方获胜" "winYou.png" 72 4 -Alpha
New-UiText "对方获胜" "winAI.png" 72 4 -Alpha
New-UiText "按 Enter 开始比赛" "idle.png" 44
New-UiText "WASD 移动 · J/K/L 左/中/右击球（球靠近球拍时按下更重更准）· 空格 道具" "help.png" 28
New-UiText "力度" "powerLabel.png" 44
New-UiText ":" "colon.png" 56 4 -Alpha
New-UiText "谁先到 11 分且领先 2 分获胜 · 每 2 分发球换人" "rule.png" 32

# ---- 三档力度 + 甜区提示文字（按下时机决定甜区档位，不需要蓄力）----
New-UiText "轻档" "shotLight.png" 32
New-UiText "中档" "shotMedium.png" 32
New-UiText "重档" "shotHeavy.png" 32
New-UiText "甜区！" "shotPerfect.png" 48 4 -Alpha
New-UiText "偏早" "shotEarly.png" 44 4 -Alpha
New-UiText "偏晚" "shotLate.png" 44 4 -Alpha
New-UiText "勉强回球" "shotWeak.png" 40 4 -Alpha

for ($i = 0; $i -le 9; $i++) {
    New-UiText "$i" ("d{0}.png" -f $i) 56 4 -Alpha
}

# ---------------------------------------------------------------------------
# 主菜单（单机 / 联机 / 设置）用到的文字
# ---------------------------------------------------------------------------
New-UiText "乒乓对决" "m_title.png" 76
New-UiText "OpenGL 3D 乒乓球 · 经典模式 / 道具赛" "m_sub.png" 30
New-UiText "人机对战" "m_single.png" 48
New-UiText "联机对战" "m_online.png" 48
New-UiText "设置" "m_settings.png" 48
New-UiText "对战设置" "m_setup.png" 52
New-UiText "经典模式" "m_mode_classic.png" 40
New-UiText "道具模式" "m_mode_item.png" 40
New-UiText "AI 强度" "m_lv_label.png" 30
New-UiText "赛制" "m_bo_label.png" 30
New-UiText "模式" "m_srv_mode.png" 30
New-UiText "扫描房间" "m_scan.png" 34
New-UiText "正在扫描…" "m_scanning.png" 26
New-UiText "没找到房间" "m_scan_none.png" 26
New-UiText "重新扫描" "m_rescan.png" 30
New-UiText "选择 AI 强度" "m_choose.png" 52
New-UiText "入门" "m_lv0.png" 44
New-UiText "简单" "m_lv1.png" 44
New-UiText "普通" "m_lv2.png" 44
New-UiText "困难" "m_lv3.png" 44
New-UiText "大师" "m_lv4.png" 44
New-UiText "返回" "m_back.png" 38
New-UiText "开始比赛" "m_start_game.png" 42
New-UiText "音量" "m_volume.png" 42
New-UiText "相机灵敏度" "m_sens.png" 42
New-UiText "显示" "m_display.png" 42
New-UiText "分辨率" "m_res.png" 42
New-UiText "窗口模式" "m_window.png" 38
New-UiText "全屏模式" "m_full.png" 38
New-UiText "－" "m_minus.png" 48
New-UiText "＋" "m_plus.png" 48
New-UiText "1000×640" "m_res0.png" 36
New-UiText "1280×800" "m_res1.png" 36
New-UiText "1600×900" "m_res2.png" 36
New-UiText "联机功能暂未开放" "m_toast.png" 38
New-UiText "Enter 快速开始 · Esc 退出 · 对局中 Tab / Esc 返回球馆" "m_hint.png" 28
New-UiText "跟显示器" "m_fps_vsync.png" 30
New-UiText "不限" "m_fps_inf.png" 30
New-UiText "帧率上限" "m_fps.png" 42
New-UiText "联机对战" "m_net_title.png" 52
New-UiText "建立房间" "m_host.png" 32
New-UiText "加入房间" "m_join.png" 32
New-UiText "对方 IP" "m_ip.png" 26
New-UiText "未连接" "m_net_idle.png" 26
New-UiText "正在连接…" "m_net_wait.png" 26
New-UiText "已连接 · 按 Enter 开局" "m_net_ok.png" 26
New-UiText "连接失败 · 检查 IP 与防火墙" "m_net_fail.png" 26
New-UiText "IP 格式不对 · 例如 192.168.1.7" "m_ip_bad.png" 24
New-UiText "点框直接输入 · Delete 清空 · 回车连接" "m_ip_tip.png" 20
New-UiText "本机地址" "m_myip.png" 26
New-UiText "局" "m_round.png" 28
New-UiText "本局结束" "m_round_end.png" 46 4 -Alpha
New-UiText "赛制" "m_rounds.png" 26
New-UiText "3局2胜" "m_bo3.png" 26
New-UiText "5局3胜" "m_bo5.png" 26
New-UiText "7局4胜" "m_bo7.png" 26
New-UiText "回合" "m_rally.png" 26
New-UiText "发球得分" "m_serve_point.png" 46 4 -Alpha
New-UiText "发球超时" "m_serve_timeout.png" 46 4 -Alpha
New-UiText "取消房间" "m_cancel.png" 26
New-UiText "Esc 取消房间" "m_net_esc.png" 22
New-UiText "等待对手加入…" "m_net_host_wait.png" 26
New-UiText "?" "m_qmark.png" 34
New-UiText "操作说明" "m_help_title.png" 40
New-UiText "移动　W A S D" "m_hk1.png" 26
New-UiText "发球　R 左 · F 中 · V 右" "m_hk2.png" 26
New-UiText "高球　U J M　正常　I K ,　扣杀　O L ." "m_hk3.png" 26
New-UiText "U I O 打左边　J K L 打中间　M , . 打右边" "m_hk4.png" 26
New-UiText "视角　鼠标拖动　Shift + 方向键微调" "m_hk5.png" 26
New-UiText "Backspace 复位相机　F1 显示击球范围" "m_hk6.png" 26
New-UiText "F2 切换帧率　F12 截图　Tab 回主菜单" "m_hk7.png" 26
New-UiText "Enter 开局　Esc 退出或返回" "m_hk8.png" 26
$letters = @{
  'A'='a';'B'='b';'C'='c';'D'='d';'E'='e';'F'='f';'G'='g';'H'='h';'I'='i';'J'='j';'K'='k';'L'='l';'M'='m'
  'N'='n';'O'='o';'P'='p';'Q'='q';'R'='r';'S'='s';'T'='t';'U'='u';'V'='v';'W'='w';'X'='x';'Y'='y';'Z'='z'
}
foreach ($k in $letters.Keys) { New-UiText $k ("m_k_" + $letters[$k] + ".png") 40 12 }
New-UiText "," "m_k_comma.png" 30
New-UiText "." "m_k_dot.png" 30
New-UiText ";" "m_k_semi.png" 30
New-UiText "'" "m_k_quote.png" 30
New-UiText "[" "m_k_lb.png" 30
New-UiText "]" "m_k_rb.png" 30
New-UiText "\" "m_k_bslash.png" 30
New-UiText "/" "m_k_slash.png" 30
New-UiText "ESC" "m_k_esc.png" 28
New-UiText "TAB" "m_k_tab.png" 28
New-UiText "CAPS" "m_k_caps.png" 26
New-UiText "ENTER" "m_k_enter.png" 26
New-UiText "SHIFT" "m_k_shift.png" 26
New-UiText "CTRL" "m_k_ctrl.png" 26
New-UiText "ALT" "m_k_alt.png" 26
New-UiText "SPACE" "m_k_space.png" 26
New-UiText "BKSP" "m_k_bksp.png" 26
for ($i = 1; $i -le 12; $i++) { New-UiText ("F" + $i) ("m_k_f" + $i + ".png") 26 }
New-UiText "移动" "m_kg_move.png" 26
New-UiText "发球" "m_kg_serve.png" 26
New-UiText "击球" "m_kg_hit.png" 26
New-UiText "视角" "m_kg_cam.png" 26
New-UiText "高球 U J M ・ 正常 I K , ・ 扣杀 O L ." "m_hkA.png" 24
New-UiText "U I O 打左边 ・ J K L 打中间 ・ M , . 打右边" "m_hkB.png" 24
New-UiText "Shift + 方向键微调 ・ Backspace 复位相机" "m_hkC.png" 24
New-UiText "F1 击球范围 ・ F2 帧率 ・ F12 截图 ・ Tab 回菜单" "m_hkD.png" 24
New-UiText "WASD 移动 ・ J / K / L 击球：打向左侧 / 中间 / 右侧" "m_hkE.png" 24
New-UiText "球靠近球拍时按下 = 甜区（重档最准最快）・偏早偏晚变轻" "m_hkF.png" 24
New-UiText "J / K / L 发球 ・ 猜球：J 选左 L 选右 ・ 空格 释放道具" "m_hkG.png" 24
New-UiText "F1 击球范围 ・ F2 帧率 ・ F12 截图 ・ Tab / Esc 返回球馆" "m_hkH.png" 24
New-UiText "Enter 开局 ・ 空格 道具 / 选台 ・ 右上角暂停 ・ Esc 逐级退出" "m_hkI.png" 24
New-UiText "↑" "m_k_up.png" 28
New-UiText "↓" "m_k_down.png" 28
New-UiText "←" "m_k_left.png" 28
New-UiText "→" "m_k_right.png" 28

# ---- 外观页（第 37 轮新增）----
New-UiText "外观" "m_looks.png" 48
New-UiText "头像" "m_lab_av.png" 34
New-UiText "乒乓球颜色" "m_lab_ball.png" 34
New-UiText "拖尾颜色" "m_lab_trail.png" 34
New-UiText "身体颜色" "m_lab_body.png" 34

# ---- 联机赛末「再来一局」（第 38 轮新增）----
# 联机打完一局不能单边重开：一个人按 Enter 就在自己这边开新局，对面还停在
# 结算画面，比分和球全对不上。所以按 Enter 只是「提议」，等对面点头才一起开。
New-UiText "再来一局？" "m_rm_title.png" 40
New-UiText "已发出请求，等对方同意" "m_rm_wait.png" 26
New-UiText "Esc 取消请求" "m_rm_esc.png" 24
New-UiText "对方想再来一局" "m_rm_ask.png" 26
New-UiText "Y 同意    N 拒绝" "m_rm_yesno.png" 30
New-UiText "对方拒绝了，按 Enter 可再申请" "m_rm_no.png" 24
New-UiText "对方已离开房间" "m_rm_gone.png" 30
New-UiText "按 Enter 提议再来一局" "m_rm_enter.png" 32
New-UiText "对方离开了，已回到主菜单" "m_rm_back.png" 24

# ---- 服务器联机（中继 + 房间号，第 39 轮新增）----
# 跨网/异地只能走「先连服务器、再按房间号配对」，所以单独一页，
# 两个输入框：服务器地址（房主把 ngrok 地址念给对方）+ 6 位房间号。
New-UiText "服务器联机" "m_srv_title.png" 48
New-UiText "远程联机" "m_remote_title.png" 52
New-UiText "局域网联机" "m_lan_title.png" 52
New-UiText "服务器地址" "m_srv_addr.png" 26
New-UiText "自动读取" "m_srv_auto.png" 20
New-UiText "未读取到服务器地址 · 请复制对方发来的地址" "m_srv_auto_none.png" 22
New-UiText "本机未配置开房环境 · 只能加入房间" "m_srv_noconfig.png" 24
New-UiText "正在启动服务器并获取公网地址…" "m_srv_starting.png" 24
New-UiText "服务器启动失败 · 检查 Python 与 cpolar 登录" "m_srv_start_fail.png" 24
New-UiText "房间号" "m_srv_code.png" 26
New-UiText "创建房间" "m_srv_host.png" 32
New-UiText "进入房间" "m_srv_join.png" 32
New-UiText "正在连服务器…" "m_srv_wait.png" 26
New-UiText "房间已开 · 房间号" "m_srv_roomok.png" 26
New-UiText "服务器连不上 · 检查地址与隧道" "m_srv_fail.png" 24
New-UiText "房间号不存在或已满" "m_srv_noroom.png" 24
New-UiText "对方已进房 · 按 Enter 开局" "m_srv_peer.png" 26
New-UiText "点框输入 · 回车提交 · Delete 清空" "m_srv_tip.png" 20
New-UiText "该地址同时给对面 · 房间号 6 位字母数字" "m_srv_tip2.png" 20
New-UiText "房间号要 6 位字母或数字" "m_srv_code_bad.png" 24
New-UiText "先填服务器地址 · 例 1.tcp.vip.cpolar.cn:20013" "m_srv_need_addr.png" 18

# 服务器页的字符字形：地址/房间号要打字母，HUD 原来只有数字贴图，
# 所以单独出一套「白笔画 + 透明底」（-Alpha），drawGlyphText 直接 alpha 混合。
for ($i = 0; $i -le 9; $i++) { New-UiText "$i" ("s_d{0}.png" -f $i) 34 4 -Alpha }
$lmap = @{
  'A'='a';'B'='b';'C'='c';'D'='d';'E'='e';'F'='f';'G'='g';'H'='h';'I'='i';'J'='j';'K'='k';'L'='l';'M'='m'
  'N'='n';'O'='o';'P'='p';'Q'='q';'R'='r';'S'='s';'T'='t';'U'='u';'V'='v';'W'='w';'X'='x';'Y'='y';'Z'='z'
}
foreach ($k in $lmap.Keys) { New-UiText $k ("s_" + $lmap[$k] + ".png") 34 3 -Alpha }
# 小写字形（cpolar / ngrok 这类域名都是小写，地址框要照着原样显示，别一律糊成大写）
foreach ($k in $lmap.Keys) { New-UiText $k.ToLower() ("sl_" + $lmap[$k] + ".png") 34 2 -Alpha }
New-UiText "." "s_dot.png" 34 1 -Alpha
New-UiText ":" "s_colon.png" 34 1 -Alpha
New-UiText "-" "s_dash.png" 34 2 -Alpha


# ---------------- 道具赛 ----------------
New-UiText "猜球定发球" "m_coin_title.png" 46 4 -Alpha
New-UiText "对方把球藏在球台下 · J 猜左 / L 猜右" "m_coin_tip.png" 26 4 -Alpha
New-UiText "把球放到球台下 · J 放左 / L 放右" "m_coin_tip_hide.png" 26 4 -Alpha
New-UiText "对方正在藏球…" "m_coin_wait_hide.png" 24 4 -Alpha
New-UiText "对方正在猜…" "m_coin_wait_guess.png" 24 4 -Alpha
New-UiText "你先发球" "m_coin_win.png" 34 4 -Alpha
New-UiText "对方先发球" "m_coin_lose.png" 34 4 -Alpha
New-UiText "球藏在左边" "m_coin_side_l.png" 24 4 -Alpha
New-UiText "球藏在右边" "m_coin_side_r.png" 24 4 -Alpha
New-UiText "左" "m_coin_left.png" 48 4 -Alpha
New-UiText "右" "m_coin_right.png" 48 4 -Alpha
New-UiText "按 J" "m_coin_key_j.png" 20 4 -Alpha
New-UiText "按 L" "m_coin_key_l.png" 20 4 -Alpha
New-UiText "?" "m_coin_q.png" 54 4 -Alpha
New-UiText "球在这里" "m_coin_ball_tag.png" 19 4 -Alpha
New-UiText "J / L 或点击卡片选择" "m_coin_pick_tip.png" 18 4 -Alpha
New-UiText "轮到你选道具" "m_pick_you.png" 26 4 -Alpha
New-UiText "对方正在选道具…" "m_pick_foe_turn.png" 26 4 -Alpha
New-UiText "等待场上玩家选道具…" "m_pick_watch.png" 24 4 -Alpha
New-UiText "已选走" "m_pick_broken.png" 18 4 -Alpha
New-UiText "选择道具" "m_pick_title.png" 46 4 -Alpha
New-UiText "J / K / L 或点击卡片选择" "m_pick_tip.png" 20 4 -Alpha
New-UiText "亮着的卡片可点选 · 选过的卡会变灰并标明归属" "m_pick_card_tip.png" 19 4 -Alpha
New-UiText "双方已选好，准备开打…" "m_pick_done.png" 24 4 -Alpha
New-UiText "你已选走" "m_card_taken_me.png" 22 4 -Alpha
New-UiText "对手已选走" "m_card_taken_foe.png" 22 4 -Alpha
New-UiText "按 J 选" "m_card_key_j.png" 18 4 -Alpha
New-UiText "按 K 选" "m_card_key_k.png" 18 4 -Alpha
New-UiText "按 L 选" "m_card_key_l.png" 18 4 -Alpha
New-UiText "球拍变大" "m_item_big.png" 34 4 -Alpha
New-UiText "对手变小" "m_item_small.png" 34 4 -Alpha
New-UiText "力量+30%" "m_item_power.png" 34 4 -Alpha
New-UiText "自己的球拍 +50%" "m_item_big_desc.png" 22 4 -Alpha
New-UiText "对手球拍 -50%" "m_item_small_desc.png" 22 4 -Alpha
New-UiText "击球力度 +30%" "m_item_power_desc.png" 22 4 -Alpha
New-UiText "你选到" "m_item_got.png" 40 4 -Alpha
New-UiText "对手选到" "m_item_foe.png" 32 4 -Alpha
New-UiText "空格释放" "m_item_space.png" 26 4 -Alpha
New-UiText "左" "m_item_l.png" 30 4 -Alpha
New-UiText "中" "m_item_m.png" 30 4 -Alpha
New-UiText "右" "m_item_r.png" 30 4 -Alpha
New-UiText "上一局胜者 · 效果减半" "m_item_half.png" 24 4 -Alpha

# ---- 联机中心（第 42 轮）：两个 tab + 找房面板 ----
New-UiText "局域网联机" "m_tab_lan.png" 34
New-UiText "远程联机" "m_tab_wan.png" 34
New-UiText "刷新" "m_refresh.png" 28
New-UiText "人" "m_pl_icon.png" 26
New-UiText "正在扫描…" "m_scan_ing.png" 28
New-UiText "服务器上没有开着的房间" "m_scan_none2.png" 24
New-UiText "开局" "m_net_start.png" 30
New-UiText "先填服务器地址" "m_need_addr.png" 26
New-UiText "我方" "m_eff_me.png" 24 4 -Alpha
New-UiText "对方" "m_eff_foe.png" 24 4 -Alpha
New-UiText "剩" "m_eff_left.png" 22 4 -Alpha
New-UiText "回合" "m_eff_round.png" 22 4 -Alpha
New-UiText "球拍被缩小" "m_eff_shrunk.png" 26 4 -Alpha

# ---- 新手教程（第 43 轮）：首次进游戏自动弹的六步引导 ----
New-UiText "新手教程" "m_tut_title.png" 30 4 -Alpha
New-UiText "教程完成，去比赛里练练吧" "m_tut_done.png" 32 4 -Alpha
New-UiText "做得好！" "m_tut_ok.png" 38 4 -Alpha
New-UiText "重看" "m_tut_replay.png" 26

# ---- 新手教程 v5（J/K/L 击球：J 左 K 中 L 右，击球方式按球高自动选）----
New-UiText "第 1 步 · 按 W A S D 走一走（四个键都要按一次）" "m_tut_s1.png" 30 4 -Alpha
New-UiText "第 2 步 · 按 J / K / L 发球：左 / 中 / 右落点各发一次" "m_tut_s2.png" 30 4 -Alpha
New-UiText "第 3 步 · 先按 W A S D 走一步，再按 J / K / L 发球" "m_tut_s3.png" 30 4 -Alpha
New-UiText "第 4 步 · 球停在你面前，用 J / K / L 各打一次（左 / 中 / 右）" "m_tut_s4.png" 30 4 -Alpha
New-UiText "第 5 步 · J 打左 K 打中 L 打右；击球方式按球高自动选" "m_tut_s5.png" 30 4 -Alpha
New-UiText "第 6 步 · 和入门 AI 打一局，打完就毕业" "m_tut_s6.png" 30 4 -Alpha
New-UiText "按 J / K / L 把球打回去（左 / 中 / 右）" "m_tut_hit_go.png" 30 4 -Alpha
New-UiText "走到球那里，再按 J / K / L 打回去" "m_tut_walk_hit.png" 26 4 -Alpha
New-UiText "Enter 继续" "m_tut_enter.png" 22 4 -Alpha
New-UiText "Esc 退出教程" "m_tut_esc.png" 22 4 -Alpha

# 单个字母键（教程里当「按键进度块」用，按过的亮起来）
foreach ($ch in @("W", "A", "S", "D", "R", "F", "V", "J", "K", "L")) {
    New-UiText $ch ("m_key_" + $ch.ToLower() + ".png") 40 6 -Alpha
}

# 鼠标击球 + R/F/V 选落点的贴图：落点区「左 / 中 / 右」+ 鼠标键「左键 / 右键 / 中键」
# （准星旁边的落点标签、教程第 2 / 4 步的进度块都用它们）
New-UiText "左" "m_aim_l.png" 40 6 -Alpha
New-UiText "中" "m_aim_m.png" 40 6 -Alpha
New-UiText "右" "m_aim_r.png" 40 6 -Alpha
New-UiText "左键" "m_mouse_l.png" 40 6 -Alpha
New-UiText "右键" "m_mouse_r.png" 40 6 -Alpha
New-UiText "中键" "m_mouse_m.png" 40 6 -Alpha

# 开场小对话
New-UiText "第一次来？" "m_tut_dlg_title.png" 34 4 -Alpha
New-UiText "用两分钟跟练一遍，" "m_tut_dlg_l1.png" 24 4 -Alpha
New-UiText "走位、发球、接球就都会了。" "m_tut_dlg_l2.png" 24 4 -Alpha
New-UiText "教程里随时按 Esc 退出；比赛中按 F3 可以再打开" "m_tut_dlg_l3.png" 20 4 -Alpha
New-UiText "开始教程" "m_tut_dlg_go.png" 26 4 -Alpha
New-UiText "先去打" "m_tut_dlg_later.png" 18 4 -Alpha

# 「?」操作说明面板底部的入口按钮
New-UiText "新手教程" "m_tut_btn.png" 24 4 -Alpha

# ---- 局域网联机大厅：主菜单「联机对战」沿用 m_online.png；下面是大厅内提示与球台面板按钮 ----
New-UiText "直接连接" "m_lan_direct.png" 26 4 -Alpha
New-UiText "自动发现" "m_lan_auto.png" 26 4 -Alpha
New-UiText "一方填对方 IP 即可互通；跨网段也能连，需允许防火墙" "m_lan_direct_tip.png" 18 4 -Alpha
New-UiText "邀请对方在这张球台对战" "m_lan_btn.png" 30 4 -Alpha
New-UiText "接受对方对战邀请" "m_lan_acc.png" 30 4 -Alpha
New-UiText "联机大厅 · 等待队友：同网段自动发现，跨网段从主菜单填对方 IP 直连" "m_lan_wait_peer.png" 22 4 -Alpha
New-UiText "本机可用地址（只显示 WLAN / 以太网等真实网卡）" "m_lan_myip.png" 18 4 -Alpha
New-UiText "正在直连等待对方回包… 确认对方也进了联机大厅且防火墙放行 UDP 45682" "m_lan_direct_wait.png" 20 4 -Alpha
New-UiText "联机大厅 · 队友已进入球馆：走到同一张球台，按空格可以邀请 / 接受对战" "m_lan_peer_ok.png" 24 4 -Alpha
New-UiText "对方邀请你在 " "m_lan_inv_pre.png" 26 4 -Alpha
New-UiText " 号球台对战 · 走过去按空格接受" "m_lan_inv_suf.png" 26 4 -Alpha
New-UiText "已向对方发出邀请 · 等对方走过来按空格接受（Esc 取消）" "m_lan_wait.png" 24 4 -Alpha
New-UiText "正在连接对手，准备开局…" "m_lan_conn.png" 28 4 -Alpha
New-UiText "WASD 走动 · 拖动转视角 · 走近球台按空格（邀请 / 接受 / 和 AI 练球）· Esc 离开大厅" "m_lan_hint.png" 20 4 -Alpha
New-UiText "和 AI 练球中 · 按 Esc 回到联机大厅" "m_lan_ai_hint.png" 24 4 -Alpha

# ---- 单机对局暂停（右上角「暂停」按钮 + 暂停浮层）----
New-UiText "暂停" "m_pause_btn.png" 24
New-UiText "已暂停" "m_pause_title.png" 44
New-UiText "继续游戏" "m_pause_continue.png" 26
New-UiText "结束对局" "m_pause_end.png" 26
New-UiText "返回菜单" "m_pause_menu.png" 26
New-UiText "P 继续 / Esc / Tab 返回球馆" "m_pause_hint.png" 20
