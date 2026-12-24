Add-Type -AssemblyName System.Drawing

# 多人房间大厅（第 40 轮）用到的文字贴图。
# 和 gen_ui.ps1 用同一套渲染规则：黑底白字，程序里按加色混合贴上去。
$outDir = "D:\Projects\AI\乒乓对决\源代码\assets\ui"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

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
                $bmp.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($lum, $c.R, $c.G, $c.B))
            }
        }
    }

    $bmp.Save("$outDir\$File", [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    $font.Dispose()
    Write-Output ("{0} -> {1}x{2}" -f $File, $w, $h)
}

# 赛制（补一档单局制，其余三档已有）
New-UiText "单局制" "m_bo1.png" 26
New-UiText "赛制"   "m_lobby_bo.png" 22

# 大厅
New-UiText "房间大厅" "m_lobby_title.png" 44
New-UiText "房主"     "m_lobby_host.png" 20
New-UiText "场上"     "m_lobby_playing.png" 20
New-UiText "排队"     "m_lobby_bench.png" 20
New-UiText "空位"     "m_lobby_empty.png" 20
New-UiText "观战"     "m_lobby_watch.png" 20
New-UiText "你"       "m_lobby_you.png" 20
New-UiText "胜"       "m_lobby_win.png" 18
New-UiText "第"       "m_lobby_no.png" 18

New-UiText "开始比赛"     "m_lobby_start.png" 30
New-UiText "等房主开始"   "m_lobby_wait_host.png" 24
New-UiText "离开房间"     "m_lobby_leave.png" 24
New-UiText "解散房间"     "m_lobby_dismiss.png" 24
New-UiText "至少 2 人才能开打" "m_lobby_need2.png" 22

# 信号
New-UiText "信号" "m_lobby_sig.png" 20
New-UiText "良好" "m_sig_ok.png" 20
New-UiText "一般" "m_sig_mid.png" 20
New-UiText "很差" "m_sig_bad.png" 20

# 提示
New-UiText "把地址和房间号发给朋友 · 最多 4 人" "m_lobby_tip.png" 18
New-UiText "观战中 · 拖动鼠标环绕球场" "m_lobby_watch_tip.png" 20
New-UiText "两人先打 · 输的下场排队 · 房主退出即解散" "m_lobby_rule.png" 18

# 远程联机改成球馆大厅流程：建房/进房即进馆，在球台处设置模式与赛制
New-UiText "建房或加入后直接进入球馆 · 在球台处选择模式与赛制" "m_srv_hall_auto.png" 20
New-UiText "把地址和房间号发给朋友 · 最多 6 人" "m_lobby_remote_tip.png" 18
New-UiText "进入球馆后在球台处选择模式与赛制" "m_net_hall_tip.png" 22

# 统一联机大厅（最多 6 人）按钮与提示
New-UiText "和 AI 对练" "m_hall_ai_play.png" 32
New-UiText "邀请对方开打" "m_hall_invite_btn.png" 24
New-UiText "邀请任意玩家开打" "m_hall_invite_any_btn.png" 22
New-UiText "等待其他玩家加入" "m_hall_invite_wait.png" 20
New-UiText "接受邀请" "m_hall_accept.png" 30
New-UiText "已邀请 · 点击取消" "m_hall_cancel_inv.png" 21
New-UiText "已接受 · 等待确认" "m_hall_wait_confirm.png" 22
New-UiText "邀请对象" "m_target_label.png" 24
New-UiText "任意玩家" "m_target_any.png" 22
New-UiText "暂无其他可邀请玩家" "m_target_none.png" 21
New-UiText "玩家 1" "m_pnum1.png" 20
New-UiText "玩家 2" "m_pnum2.png" 20
New-UiText "玩家 3" "m_pnum3.png" 20
New-UiText "玩家 4" "m_pnum4.png" 20
New-UiText "玩家 5" "m_pnum5.png" 20
New-UiText "玩家 6" "m_pnum6.png" 20

# 大厅 HUD 拼句
New-UiText "房间人数" "m_room_pre.png" 20
New-UiText "/ 6" "m_room_suf.png" 17
New-UiText "玩家" "m_sig_who.png" 24
New-UiText "在" "m_sig_at.png" 24
New-UiText "号球台邀请" "m_sig_inv_mid.png" 24
New-UiText "对战" "m_sig_inv_end.png" 24
New-UiText "邀请你到" "m_sig_me_mid.png" 25
New-UiText "号球台 · 点击左上角邀请列表接受" "m_sig_me_end.png" 24
New-UiText "号球台邀请所有人" "m_sig_all_inv_end.png" 24
New-UiText "等待" "m_myinv_pre.png" 24
New-UiText "接受邀请 · 邀请在" "m_myinv_mid.png" 24
New-UiText "公开邀请 · 等待任意玩家 · 在" "m_myinv_any_pre.png" 23
New-UiText "号球台" "m_myinv_end.png" 24
New-UiText "号球台对战" "m_match_sig_end.png" 24
New-UiText "与" "m_match_and.png" 24

# 玩家列表 / 邀请列表 / 昵称 / 球台号
New-UiText "可接受的邀请 · 点击接受" "m_inv_title.png" 18
New-UiText "公开" "m_inv_public.png" 17
New-UiText "联机昵称" "m_nick_label.png" 20
New-UiText "字母/数字，最多12位" "m_nick_ph.png" 20
New-UiText "当前选中" "m_table_cur_pre.png" 24

# 对局右上角网络质量
New-UiText "网络" "m_net_label.png" 20
New-UiText "检测中" "m_net_checking.png" 18
New-UiText "按 Esc 或 Tab 回到球馆 · 重新选台再来" "m_lobby_over_back.png" 32

# 大厅等待 / 操作提示（最多 6 人版本）
New-UiText "联机大厅 · 等待其他玩家加入：同网段自动发现，跨网段填对方 IP 直连" "m_lan_wait_peer.png" 22
New-UiText "已有其他玩家进入球馆：走到球台按空格，可邀请对战或和 AI 对练" "m_lan_peer_ok.png" 24
New-UiText "WASD 走动 · 拖动转视角 · 走近球台按空格（邀请 / 接受 / 和 AI 练球）· Esc 离开房间" "m_lan_hint.png" 20