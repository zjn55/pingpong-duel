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

# 远程联机改成 1v1 球馆大厅流程：等待页提示两人到齐后自动进馆
New-UiText "两人到齐后自动进入球馆 · 选球台邀请开打" "m_srv_hall_auto.png" 20
New-UiText "把地址和房间号发给朋友 · 1v1 对战" "m_lobby_remote_tip.png" 18