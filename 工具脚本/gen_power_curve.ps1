# 生成《乒乓对决》击球力度函数图（当前规则：连续力度 0.90~1.20，中间平缓、两端变陡）
# 公式：u = min(|Δ| / 0.20, 1)，p = 0.90 + 0.30 × (1 - u²)
# 运行：pwsh -NoProfile -ExecutionPolicy Bypass -File 工具脚本\gen_power_curve.ps1
Add-Type -AssemblyName System.Drawing

$W = 1400
$H = 840
$outPath = Join-Path $PSScriptRoot '..\击球力度曲线.png'

$bmp = New-Object System.Drawing.Bitmap $W, $H
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
$g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality

function Color([int]$a, [int]$r, [int]$gr, [int]$b) {
    return [System.Drawing.Color]::FromArgb($a, $r, $gr, $b)
}
function Font([float]$size, [bool]$bold) {
    $style = if ($bold) { [System.Drawing.FontStyle]::Bold } else { [System.Drawing.FontStyle]::Regular }
    return New-Object System.Drawing.Font('Microsoft YaHei', $size, $style, [System.Drawing.GraphicsUnit]::Pixel)
}
function Text($gr, [string]$s, $font, $color, [float]$x, [float]$y) {
    $br = New-Object System.Drawing.SolidBrush($color)
    $gr.DrawString($s, $font, $br, $x, $y)
    $br.Dispose()
}
function TextCenter($gr, [string]$s, $font, $color, [float]$cx, [float]$y) {
    $br = New-Object System.Drawing.SolidBrush($color)
    $sf = New-Object System.Drawing.StringFormat
    $sf.Alignment = [System.Drawing.StringAlignment]::Center
    $gr.DrawString($s, $font, $br, $cx, $y, $sf)
    $sf.Dispose(); $br.Dispose()
}

$cBg = Color 255 15 23 42
$cPanel = Color 255 20 30 52
$cGrid = Color 255 42 58 84
$cAxis = Color 255 100 116 139
$cWhite = Color 255 241 245 249
$cGray = Color 255 148 163 184
$cGray2 = Color 255 100 116 139
$cCurve = Color 255 56 189 248
$cGold = Color 255 250 204 21
$cDot = Color 255 250 204 21
$cDim = Color 255 71 85 105

# ---- 坐标系 ----
$L = 120.0; $R = 1320.0; $T = 190.0; $B = 700.0
$xMin = -220.0; $xMax = 220.0
$yMin = 0.84; $yMax = 1.24

function X([double]$ms) { return $L + ($ms - $xMin) / ($xMax - $xMin) * ($R - $L) }
function Y([double]$p)  { return $B - ($p - $yMin) / ($yMax - $yMin) * ($B - $T) }
function PowerAt([double]$ms) {
    $u = [Math]::Abs($ms) / 200.0
    if ($u -gt 1.0) { $u = 1.0 }
    return 0.90 + 0.30 * (1.0 - $u * $u)
}

# 背景
$g.Clear($cBg)

# 标题
$fTitle = Font 34 $true
$fSub = Font 17 $false
Text $g '击球力度随按键时机变化' $fTitle $cWhite 70 34
Text $g 'p = 0.90 + 0.30 × (1 − u²)，u = min(|Δ| / 200ms, 1)　｜　中间斜率低、越靠两端斜率越高' $fSub $cGray 72 88

# 绘图面板
$panelBrush = New-Object System.Drawing.SolidBrush($cPanel)
$g.FillRectangle($panelBrush, [float]($L - 10), [float]($T - 10), [float]($R - $L + 20), [float]($B - $T + 20))
$panelBrush.Dispose()

# 网格与刻度
$penGrid = New-Object System.Drawing.Pen($cGrid, 1.0)
for ($ms = -200; $ms -le 200; $ms += 40) {
    $px = [float](X $ms)
    $g.DrawLine($penGrid, $px, [float]$T, $px, [float]$B)
    $fTick = Font 14 $false
    TextCenter $g ("{0}" -f $ms) $fTick $cGray $px ([float]($B + 10))
}
for ($yv = 0.85; $yv -le 1.20; $yv += 0.05) {
    $py = [float](Y $yv)
    $g.DrawLine($penGrid, [float]$L, $py, [float]$R, $py)
    $fTick = Font 14 $false
    $label = '{0:F2}' -f $yv
    $br = New-Object System.Drawing.SolidBrush($cGray)
    $sf = New-Object System.Drawing.StringFormat
    $sf.Alignment = [System.Drawing.StringAlignment]::Far
    $g.DrawString($label, $fTick, $br, [float]($L - 14), [float]($py - 10), $sf)
    $sf.Dispose(); $br.Dispose()
}
$penGrid.Dispose()

# 坐标轴
$penAxis = New-Object System.Drawing.Pen($cAxis, 2.0)
$g.DrawLine($penAxis, [float]$L, [float]$B, [float]$R, [float]$B)
$g.DrawLine($penAxis, [float]$L, [float]$T, [float]$L, [float]$B)
$penAxis.Dispose()

# 0ms / 1.00 参考线
$penRef = New-Object System.Drawing.Pen($cDim, 1.5)
$penRef.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dash
$g.DrawLine($penRef, [float](X 0), [float]$T, [float](X 0), [float]$B)
$g.DrawLine($penRef, [float]$L, [float](Y 1.00), [float]$R, [float](Y 1.00))
$penRef.Dispose()

# 曲线（含 ±200ms 外的 0.90 平台）
$pts = New-Object 'System.Drawing.PointF[]' 441
for ($i = 0; $i -lt 441; $i++) {
    $ms = -220.0 + $i
    $pts[$i] = New-Object System.Drawing.PointF([float](X $ms), [float](Y (PowerAt $ms)))
}
$penCurve = New-Object System.Drawing.Pen($cCurve, 5.0)
$penCurve.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
$g.DrawLines($penCurve, $pts)
$penCurve.Dispose()

# 关键点
$keys = @(
    @{ ms = 0;    label = '0ms  →  1.20';   dx = 12;  dy = -32 },
    @{ ms = 40;   label = '±40ms  ≈ 1.19';  dx = 14;  dy = -30 },
    @{ ms = -40;  label = '';               dx = 0;   dy = 0 },
    @{ ms = 80;   label = '±80ms  ≈ 1.15';  dx = 14;  dy = -30 },
    @{ ms = -80;  label = '';               dx = 0;   dy = 0 },
    @{ ms = 130;  label = '±130ms ≈ 1.07';  dx = 14;  dy = -30 },
    @{ ms = -130; label = '';               dx = 0;   dy = 0 },
    @{ ms = 160;  label = '±160ms ≈ 1.01';  dx = 14;  dy = -30 },
    @{ ms = -160; label = '';               dx = 0;   dy = 0 },
    @{ ms = 200;  label = '±200ms = 0.90';  dx = -120; dy = 30 },
    @{ ms = -200; label = '';               dx = 0;   dy = 0 }
)
foreach ($k in $keys) {
    $px = [float](X $k.ms)
    $py = [float](Y (PowerAt $k.ms))
    $br = New-Object System.Drawing.SolidBrush($cDot)
    $g.FillEllipse($br, [float]($px - 6), [float]($py - 6), 12.0, 12.0)
    $br.Dispose()
    if ($k.label -ne '') {
        Text $g $k.label (Font 15 $true) $cGold ([float]($px + $k.dx)) ([float]($py + $k.dy))
    }
}

# 轴向提示
Text $g '偏早 ←' (Font 15 $false) $cGray2 200 764
Text $g '→ 偏晚' (Font 15 $false) $cGray2 1120 764
TextCenter $g '按键时机偏差 Δ（ms）' (Font 17 $true) $cWhite 720 794
# 竖排 y 轴标题用旋转
$state = $g.Save()
$g.TranslateTransform(38, 445)
$g.RotateTransform(-90)
TextCenter $g '力度倍率（原正常击球 = 1.00）' (Font 16 $true) $cGray 0 0
$g.Restore($state)

$bmp.Save($outPath, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose()
$bmp.Dispose()
Write-Output ("已生成：" + $outPath)