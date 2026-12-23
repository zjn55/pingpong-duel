# 生成《乒乓对决》甜区分布图（参数与当前代码一致：±40ms 甜区 20% / ±40~160ms 正常 60% / 以外轻档 20%）
# 运行：pwsh -NoProfile -ExecutionPolicy Bypass -File 工具脚本\gen_sweet_map.ps1
Add-Type -AssemblyName System.Drawing

$W = 1600
$H = 900
$outPath = Join-Path $PSScriptRoot '..\甜区分布图.png'

$bmp = New-Object System.Drawing.Bitmap $W, $H
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
$g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality

function Color([int]$a, [int]$r, [int]$gr, [int]$b) {
    return [System.Drawing.Color]::FromArgb($a, $r, $gr, $b)
}
function Brush([System.Drawing.Color]$c) {
    return New-Object System.Drawing.SolidBrush $c
}
function Font([float]$size, [bool]$bold) {
    $style = if ($bold) { [System.Drawing.FontStyle]::Bold } else { [System.Drawing.FontStyle]::Regular }
    return New-Object System.Drawing.Font('Microsoft YaHei', $size, $style, [System.Drawing.GraphicsUnit]::Pixel)
}
function RoundPath([float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = $r * 2
    $p.AddArc($x, $y, $d, $d, 180, 90)
    $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
    $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $p.CloseFigure()
    return $p
}
function FillRound($gr, $color, [float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
    $p = RoundPath $x $y $w $h $r
    $br = Brush $color
    $gr.FillPath($br, $p)
    $br.Dispose(); $p.Dispose()
}
function StrokeRound($gr, $color, [float]$x, [float]$y, [float]$w, [float]$h, [float]$r, [float]$width) {
    $p = RoundPath $x $y $w $h $r
    $pen = New-Object System.Drawing.Pen($color, $width)
    $gr.DrawPath($pen, $p)
    $pen.Dispose(); $p.Dispose()
}
function Text($gr, [string]$s, $font, $color, [float]$x, [float]$y) {
    $br = Brush $color
    $gr.DrawString($s, $font, $br, $x, $y)
    $br.Dispose()
}
function TextCenter($gr, [string]$s, $font, $color, [float]$cx, [float]$y) {
    $br = Brush $color
    $sf = New-Object System.Drawing.StringFormat
    $sf.Alignment = [System.Drawing.StringAlignment]::Center
    $gr.DrawString($s, $font, $br, $cx, $y, $sf)
    $sf.Dispose(); $br.Dispose()
}
function TextCenterBox($gr, [string]$s, $font, $color, [float]$x, [float]$y, [float]$w, [float]$h) {
    $br = Brush $color
    $sf = New-Object System.Drawing.StringFormat
    $sf.Alignment = [System.Drawing.StringAlignment]::Center
    $sf.LineAlignment = [System.Drawing.StringAlignment]::Center
    $gr.DrawString($s, $font, $br, (New-Object System.Drawing.RectangleF($x, $y, $w, $h)), $sf)
    $sf.Dispose(); $br.Dispose()
}

$cBg0 = Color 255 12 19 32
$cBg1 = Color 255 18 28 46
$cPanel = Color 255 22 34 52
$cPanel2 = Color 255 17 27 43
$cBorder = Color 255 42 60 84
$cWhite = Color 255 241 245 249
$cGray = Color 255 148 163 184
$cGray2 = Color 255 100 116 139
$cGold = Color 255 250 204 21
$cGoldDim = Color 255 120 100 34
$cCyan = Color 255 56 189 248
$cCyanDim = Color 255 20 60 82
$cOrange = Color 255 251 146 60
$cOrangeDim = Color 255 70 42 24

# 背景渐变
$bgRect = New-Object System.Drawing.Rectangle(0, 0, $W, $H)
$bgBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush($bgRect, $cBg0, $cBg1, 20.0)
$g.FillRectangle($bgBrush, $bgRect)
$bgBrush.Dispose()

# 标题
$fTitle = Font 42 $true
$fSub = Font 18 $false
Text $g '乒乓对决 · 甜区分布图' $fTitle $cWhite 60 36
Text $g '按下 J / K / L 的时机偏差（相对球到达判定盒中心、球靠近球拍的一刻）' $fSub $cGray 64 98

# ============ 左侧：同心甜区示意 ============
$lx = 60; $ly = 140; $lw = 520; $lh = 640
FillRound $g $cPanel $lx $ly $lw $lh 22
StrokeRound $g $cBorder $lx $ly $lw $lh 22 1.5
$fH2 = Font 22 $true
Text $g '甜区同心分布' $fH2 $cGold 92 166
Text $g '越靠中心：力度越大 · 落点越准 · 拖尾越长' (Font 15 $false) $cGray 92 202

$cx = 320; $cy = 460
# 外圈（轻档）
$brOuter = Brush $cOrangeDim
$g.FillEllipse($brOuter, $cx - 185, $cy - 185, 370, 370); $brOuter.Dispose()
$penOuter = New-Object System.Drawing.Pen($cOrange, 2.5)
$penOuter.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dash
$g.DrawEllipse($penOuter, $cx - 185, $cy - 185, 370, 370); $penOuter.Dispose()
# 中圈（中档）
$brMid = Brush $cCyanDim
$g.FillEllipse($brMid, $cx - 112, $cy - 112, 224, 224); $brMid.Dispose()
$penMid = New-Object System.Drawing.Pen($cCyan, 2.5)
$penMid.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dash
$g.DrawEllipse($penMid, $cx - 112, $cy - 112, 224, 224); $penMid.Dispose()
# 内圈（甜区）
$brSweet = Brush (Color 235 250 204 21)
$g.FillEllipse($brSweet, $cx - 50, $cy - 50, 100, 100); $brSweet.Dispose()
$penSweet = New-Object System.Drawing.Pen($cWhite, 2)
$g.DrawEllipse($penSweet, $cx - 50, $cy - 50, 100, 100); $penSweet.Dispose()

$fRingS = Font 17 $true
$fRingM = Font 14 $false
TextCenter $g '甜区' (Font 23 $true) (Color 255 40 30 5) $cx ($cy - 40)
TextCenter $g '±40ms' (Font 14 $true) (Color 255 40 30 5) $cx ($cy - 6)
TextCenter $g '重档 20%' (Font 12 $true) (Color 255 40 30 5) $cx ($cy + 16)
TextCenter $g '±40 ~ 160ms' (Font 15 $true) $cCyan $cx ($cy - 96)
TextCenter $g '中档 · 60% · ×1.04' (Font 14 $true) $cCyan $cx ($cy - 72)
TextCenter $g '> ±160ms' (Font 15 $true) $cOrange $cx ($cy - 168)
TextCenter $g '轻档 · 20% · ×0.88' (Font 14 $true) $cOrange $cx ($cy - 144)

TextCenter $g '偏早' (Font 14 $true) $cOrange 168 440
TextCenter $g '偏晚' (Font 14 $true) $cOrange 472 440
TextCenter $g '← 提前按' (Font 13 $false) $cGray2 168 464
TextCenter $g '晚按 →' (Font 13 $false) $cGray2 472 464

FillRound $g $cPanel2 92 692 456 58 12
TextCenterBox $g '甜区中心 = 球靠近球拍的一刻，不显示光圈' (Font 16 $true) $cWhite 92 692 456 58

# ============ 右侧上：时机时间轴 ============
$rx = 610; $ry = 140; $rw = 930; $rh = 270
FillRound $g $cPanel $rx $ry $rw $rh 22
StrokeRound $g $cBorder $rx $ry $rw $rh 22 1.5
Text $g '时机分布：早按 vs 晚按' $fH2 $cWhite 642 164
Text $g '±200ms 区间内占比：轻档 20% · 中档 60% · 重档 20%　｜　偏早球偏短，偏晚球偏长' (Font 14 $false) $cGray 642 198

$bx0 = 670; $bx1 = 1480; $bw = $bx1 - $bx0; $bcy = 1075
$pPerMs = ($bx1 - $bx0) / 400.0
$xPlus160 = $bcy - 160 * $pPerMs
$xPlus40  = $bcy - 40 * $pPerMs
$xMinus40 = $bcy + 40 * $pPerMs
$xMinus160 = $bcy + 160 * $pPerMs
$by = 244; $bh = 58

# 条块：轻档 20%（两侧各 40ms）、中档 60%（两侧各 120ms）、甜区 20%（±40ms）
FillRound $g $cOrangeDim $bx0 $by ($xPlus160 - $bx0) 12 10
FillRound $g $cCyanDim $xPlus160 $by ($xPlus40 - $xPlus160) 12 10
FillRound $g (Color 255 253 224 71) $xPlus40 $by ($xMinus40 - $xPlus40) 12 10
FillRound $g $cCyanDim $xMinus40 $by ($xMinus160 - $xMinus40) 12 10
FillRound $g $cOrangeDim $xMinus160 $by ($bx1 - $xMinus160) 12 10

# 边线
$penLine = New-Object System.Drawing.Pen((Color 140 250 204 21), 1.5)
$penLine.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dash
foreach ($xx in @($xPlus160, $xPlus40, $xMinus40, $xMinus160)) {
    $g.DrawLine($penLine, [float]$xx, [float]($by - 8), [float]$xx, [float]($by + $bh + 8))
}
$penLine.Dispose()

$cCyanBright = Color 255 125 211 252
$cOrangeBright = Color 255 253 186 116
$cSweetText = Color 255 24 18 2
TextCenterBox $g '轻档' (Font 13 $true) $cOrangeBright $bx0 $by ($xPlus160 - $bx0) $bh
TextCenterBox $g '中档 · 正常' (Font 15 $true) $cCyanBright $xPlus160 $by ($xPlus40 - $xPlus160) $bh
TextCenterBox $g '甜区 · 重档' (Font 17 $true) $cSweetText $xPlus40 $by ($xMinus40 - $xPlus40) $bh
TextCenterBox $g '中档 · 正常' (Font 15 $true) $cCyanBright $xMinus40 $by ($xMinus160 - $xMinus40) $bh
TextCenterBox $g '轻档' (Font 13 $true) $cOrangeBright $xMinus160 $by ($bx1 - $xMinus160) $bh

# 时间刻度
$fTick = Font 14 $true
$tickColor = $cGray
TextCenter $g '+200ms' $fTick $tickColor $bx0 ($by + $bh + 12)
TextCenter $g '+160ms' $fTick $cOrange $xPlus160 ($by + $bh + 12)
TextCenter $g '+40ms' $fTick $cGold $xPlus40 ($by + $bh + 12)
TextCenter $g '0' $fTick $cWhite $bcy ($by + $bh + 12)
TextCenter $g '-40ms' $fTick $cGold $xMinus40 ($by + $bh + 12)
TextCenter $g '-160ms' $fTick $cOrange $xMinus160 ($by + $bh + 12)
TextCenter $g '-200ms' $fTick $tickColor $bx1 ($by + $bh + 12)

TextCenter $g '超过 ±160ms 为轻档（±200ms 外仍按轻档算），最低 ≈ 0.88× 球速，不会软绵绵' (Font 14 $false) $cGray 1060 356

# ============ 右侧下：三档数据卡 ============
$cy0 = 432; $ch = 348; $gap = 16
$cw = ($rw - $gap * 2) / 3.0
$cards = @(
    @{ x = $rx; title = '轻档 · 勉强 · 20%'; power = '×0.88'; color = $cOrange; dim = $cOrangeDim; timing = '> ±160ms（偏早/偏晚）'; trail = '3 颗（约 0.08m）'; place1 = '偏早：落点偏短'; place2 = '偏晚：落点偏长、易出界'; acc = '误差最大，只保留基础力度' },
    @{ x = $rx + $cw + $gap; title = '中档 · 正常 · 60%'; power = '×1.04'; color = $cCyan; dim = $cCyanDim; timing = '±40ms ~ ±160ms'; trail = '6 颗（约 0.17m）'; place1 = '落点居中，轻微偏短/偏长'; place2 = '正常回击，稳定'; acc = '误差小，适合大多数来球' },
    @{ x = $rx + ($cw + $gap) * 2; title = '重档 · 甜区 · 20%'; power = '×1.35'; color = $cGold; dim = (Color 255 70 58 20); timing = '±40ms 内'; trail = '10 颗（约 0.28m）'; place1 = '落点逼近底线，最冲'; place2 = '精度最高、拖尾最长'; acc = '甜区加成：高球更高，扣杀更快' }
)
$fCardTitle = Font 22 $true
$fPower = Font 44 $true
$fLabel = Font 13 $false
$fRow = Font 15 $false
$fRowB = Font 15 $true
foreach ($card in $cards) {
    $x = [float]$card.x
    FillRound $g $cPanel $x $cy0 $cw $ch 18
    StrokeRound $g $cBorder $x $cy0 $cw $ch 18 1.2
    # 顶部强调条
    $bar = Brush $card.color
    $g.FillRectangle($bar, [float]($x + 18), [float]$cy0, [float]($cw - 36), 4)
    $bar.Dispose()

    Text $g $card.title $fCardTitle $card.color ([float]($x + 20)) ([float]($cy0 + 20))
    Text $g $card.power $fPower $card.color ([float]($x + 20)) ([float]($cy0 + 64))
    Text $g '球速倍率' $fLabel $cGray ([float]($x + 24)) ([float]($cy0 + 126))

    $penSep = New-Object System.Drawing.Pen($cBorder, 1)
    $g.DrawLine($penSep, [float]($x + 20), [float]($cy0 + 156), [float]($x + $cw - 20), [float]($cy0 + 156))
    $penSep.Dispose()

    $ry2 = $cy0 + 170
    Text $g '时机' $fLabel $cGray2 ([float]($x + 22)) ([float]$ry2)
    Text $g $card.timing $fRowB $cWhite ([float]($x + 84)) ([float]($ry2 - 1))
    $ry2 += 38
    Text $g '拖尾' $fLabel $cGray2 ([float]($x + 22)) ([float]$ry2)
    Text $g $card.trail $fRow $cWhite ([float]($x + 84)) ([float]($ry2 - 1))
    $ry2 += 38
    Text $g '落点' $fLabel $cGray2 ([float]($x + 22)) ([float]$ry2)
    Text $g $card.place1 $fRow $cWhite ([float]($x + 84)) ([float]($ry2 - 1))
    $ry2 += 28
    Text $g $card.place2 $fRow $cWhite ([float]($x + 84)) ([float]($ry2 - 1))
    $ry2 += 38
    Text $g '特点' $fLabel $cGray2 ([float]($x + 22)) ([float]$ry2)
    Text $g $card.acc $fRow $cGray ([float]($x + 84)) ([float]($ry2 - 1))
}

# ============ 底部：动作规则 ============
$fy = 812
FillRound $g $cPanel2 60 $fy 1480 58 14
StrokeRound $g $cBorder 60 $fy 1480 58 14 1
Text $g '按球高自动选动作：' (Font 16 $true) $cWhite 84 826
Text $g '低球 < 0.88m → 放高球' (Font 16 $true) $cCyan 300 826
Text $g '中段 0.88~1.24m → 正常回击' (Font 16 $true) $cWhite 580 826
Text $g '高球 > 1.24m → 扣杀' (Font 16 $true) $cGold 900 826
Text $g '甜区质量越好在对应动作上继续加成' (Font 14 $false) $cGray 1160 829

Text $g '注：力度为甜区核心倍率，不含道具加成；屏幕不绘制光圈，击球质量通过拖尾长度、落点与反馈文字判断。' (Font 13 $false) $cGray2 62 878

$bmp.Save($outPath, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose()
$bmp.Dispose()
Write-Output "已生成：$outPath"