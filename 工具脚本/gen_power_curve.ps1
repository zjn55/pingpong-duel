# 生成《乒乓对决》击球力度函数图（当前规则：左右不对称渐近曲线）
# 偏晚 Δ<0 更缓并渐近 0.95；偏早 Δ>0 更快并渐近 0.90；0ms 最高 1.10；全程无水平截断
# w(Δ)=200-40·tanh(Δ/25)，L(Δ)=0.925-0.025·tanh(Δ/25)，t=Δ/w，P=L+(1.10-L)·exp(-t²-1.5·t⁴)
# 运行：pwsh -NoProfile -ExecutionPolicy Bypass -File 工具脚本\gen_power_curve.ps1
Add-Type -AssemblyName System.Drawing

$W = 1500; $H = 960
$outPath = Join-Path $PSScriptRoot '..\docs\images\击球力度曲线.png'

$bmp = New-Object System.Drawing.Bitmap $W, $H
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
$g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality

function Color([int]$a, [int]$r, [int]$gr, [int]$b) { return [System.Drawing.Color]::FromArgb($a, $r, $gr, $b) }
function Font([float]$size, [bool]$bold) {
    $style = if ($bold) { [System.Drawing.FontStyle]::Bold } else { [System.Drawing.FontStyle]::Regular }
    return New-Object System.Drawing.Font('Microsoft YaHei', $size, $style, [System.Drawing.GraphicsUnit]::Pixel)
}
function Text($gr, [string]$s, $font, $color, [float]$x, [float]$y) {
    $br = New-Object System.Drawing.SolidBrush($color); $gr.DrawString($s, $font, $br, $x, $y); $br.Dispose()
}
function TextCenter($gr, [string]$s, $font, $color, [float]$cx, [float]$y) {
    $br = New-Object System.Drawing.SolidBrush($color)
    $sf = New-Object System.Drawing.StringFormat; $sf.Alignment = [System.Drawing.StringAlignment]::Center
    $gr.DrawString($s, $font, $br, $cx, $y, $sf); $sf.Dispose(); $br.Dispose()
}
function TextRight($gr, [string]$s, $font, $color, [float]$x, [float]$y) {
    $br = New-Object System.Drawing.SolidBrush($color)
    $sf = New-Object System.Drawing.StringFormat; $sf.Alignment = [System.Drawing.StringAlignment]::Far
    $gr.DrawString($s, $font, $br, $x, $y, $sf); $sf.Dispose(); $br.Dispose()
}

$cBg = Color 255 13 20 34
$cPanel = Color 255 20 31 52
$cPanelBorder = Color 255 38 56 82
$cGrid = Color 255 34 49 72
$cAxis = Color 255 92 108 132
$cWhite = Color 255 241 245 249
$cGray = Color 255 154 169 190
$cGray2 = Color 255 100 116 139
$cLate = Color 255 56 189 248
$cEarly = Color 255 251 146 60
$cGold = Color 255 250 204 21
$cDim = Color 255 66 82 108
$cShade = Color 255 17 44 64

$g.Clear($cBg)

Text $g '最终方案 · 单函数渐近版' (Font 34 $true) $cWhite 54 28
Text $g 'Δ < 0 = 偏晚，渐近 0.95　｜　Δ > 0 = 偏早，渐近 0.90　｜　0ms = 1.10　｜　全程无平段' (Font 16 $false) $cGray 56 82

# 图例
$brLate = New-Object System.Drawing.SolidBrush($cLate); $g.FillRectangle($brLate, 1100, 36, 26, 6); $brLate.Dispose()
Text $g '偏晚 Δ<0（更缓，渐近 0.95）' (Font 14 $true) $cLate 1136 25
$brEarly = New-Object System.Drawing.SolidBrush($cEarly); $g.FillRectangle($brEarly, 1100, 66, 26, 6); $brEarly.Dispose()
Text $g '偏早 Δ>0（更快，渐近 0.90）' (Font 14 $true) $cEarly 1136 55

# 单函数：
# w(Δ) = 200 - 40*tanh(Δ/25)
# L(Δ) = 0.925 - 0.025*tanh(Δ/25)
# t = Δ / w
# P = L + (1.10 - L) * exp(-t² - 1.5*t⁴)
function PowerAt([double]$ms) {
    $th = [Math]::Tanh($ms / 25.0)
    $w = 200.0 - 40.0 * $th
    $L = 0.925 - 0.025 * $th
    $t = $ms / $w
    $t2 = $t * $t
    $expo = -$t2 - 1.5 * $t2 * $t2
    return $L + (1.10 - $L) * [Math]::Exp($expo)
}

$px0 = 112.0; $pt0 = 148.0; $pw = 1300.0; $ph = 590.0
$xMin = -320.0; $xMax = 260.0; $yMin = 0.88; $yMax = 1.18
function X([double]$ms) { return $px0 + ($ms - $xMin) / ($xMax - $xMin) * $pw }
function Y([double]$p)  { return $pt0 + $ph - ($p - $yMin) / ($yMax - $yMin) * $ph }

$brPanel = New-Object System.Drawing.SolidBrush($cPanel)
$g.FillRectangle($brPanel, 44.0, 118.0, 1416.0, 672.0)
$brPanel.Dispose()
$penBorder = New-Object System.Drawing.Pen($cPanelBorder, 1.5)
$g.DrawRectangle($penBorder, 44.0, 118.0, 1416.0, 672.0)
$penBorder.Dispose()

# 左半区底色
$brShade = New-Object System.Drawing.SolidBrush($cShade)
$g.FillRectangle($brShade, [float]$px0, [float]$pt0, [float]((X 0) - $px0), [float]$ph)
$brShade.Dispose()

# 网格
$penGrid = New-Object System.Drawing.Pen($cGrid, 1.0)
foreach ($ms in @(-300, -200, -100, 0, 100, 200)) {
    $gx = [float](X $ms)
    $g.DrawLine($penGrid, $gx, [float]$pt0, $gx, [float]($pt0 + $ph))
    TextCenter $g ("{0}" -f $ms) (Font 13 $false) $cGray $gx ([float]($pt0 + $ph + 8))
}
foreach ($yv in @(0.90, 0.95, 1.00, 1.05, 1.10, 1.15)) {
    $gy = [float](Y $yv)
    $g.DrawLine($penGrid, [float]$px0, $gy, [float]($px0 + $pw), $gy)
    TextRight $g ('{0:F2}' -f $yv) (Font 13 $false) $cGray ([float]($px0 - 10)) ([float]($gy - 10))
}
$penGrid.Dispose()

# 坐标轴
$penAxis = New-Object System.Drawing.Pen($cAxis, 1.8)
$g.DrawLine($penAxis, [float]$px0, [float]($pt0 + $ph), [float]($px0 + $pw), [float]($pt0 + $ph))
$g.DrawLine($penAxis, [float]$px0, [float]$pt0, [float]$px0, [float]($pt0 + $ph))
$penAxis.Dispose()

# 渐近线（左右分别用各自颜色虚线）
$penAsymL = New-Object System.Drawing.Pen($cLate, 1.6); $penAsymL.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dash
$penAsymE = New-Object System.Drawing.Pen($cEarly, 1.6); $penAsymE.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dash
$g.DrawLine($penAsymL, [float]$px0, [float](Y 0.95), [float](X 0), [float](Y 0.95))
$g.DrawLine($penAsymE, [float](X 0), [float](Y 0.90), [float]($px0 + $pw), [float](Y 0.90))
$penAsymL.Dispose(); $penAsymE.Dispose()

# 0ms 参考线
$penRef = New-Object System.Drawing.Pen($cDim, 1.2); $penRef.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dash
$g.DrawLine($penRef, [float](X 0), [float]$pt0, [float](X 0), [float]($pt0 + $ph))
$penRef.Dispose()

# 曲线
$penLate = New-Object System.Drawing.Pen($cLate, 5.0); $penLate.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
$penEarly = New-Object System.Drawing.Pen($cEarly, 5.0); $penEarly.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round

$nLeft = 320
$leftPts = New-Object 'System.Drawing.PointF[]' ($nLeft + 1)
for ($i = 0; $i -le $nLeft; $i++) {
    $ms = -320.0 + $i
    $leftPts[$i] = New-Object System.Drawing.PointF([float](X $ms), [float](Y (PowerAt $ms)))
}
$g.DrawLines($penLate, $leftPts)

$nRight = 260
$rightPts = New-Object 'System.Drawing.PointF[]' ($nRight + 1)
for ($i = 0; $i -le $nRight; $i++) {
    $ms = [double]$i
    $rightPts[$i] = New-Object System.Drawing.PointF([float](X $ms), [float](Y (PowerAt $ms)))
}
$g.DrawLines($penEarly, $rightPts)
$penLate.Dispose(); $penEarly.Dispose()

# 关键点标注辅助
function DrawDot([double]$ms, [double]$p, $color) {
    $br = New-Object System.Drawing.SolidBrush($color)
    $g.FillEllipse($br, [float]((X $ms) - 5.5), [float]((Y $p) - 5.5), 11.0, 11.0)
    $br.Dispose()
}

DrawDot 0 1.10 $cGold
Text $g '0ms → 1.10' (Font 14 $true) $cGold ([float]((X 0) + 10)) ([float]((Y 1.10) - 26))

DrawDot -200 (PowerAt -200) $cLate
TextRight $g '−200ms → 0.986' (Font 13 $true) $cLate ([float]((X -200) - 10)) ([float]((Y (PowerAt -200)) - 27))

DrawDot 100 (PowerAt 100) $cEarly
Text $g '+100ms → 1.008' (Font 13 $true) $cEarly ([float]((X 100) + 10)) ([float]((Y (PowerAt 100)) - 27))

DrawDot 160 (PowerAt 160) $cEarly
Text $g '+160ms → 0.916' (Font 13 $true) $cEarly ([float]((X 160) + 10)) ([float]((Y (PowerAt 160)) - 27))

DrawDot 200 (PowerAt 200) $cEarly
Text $g '+200ms → 0.901' (Font 13 $true) $cEarly ([float]((X 200) + 10)) ([float]((Y 0.901) - 27))

# 渐近标注（放在虚线下方空白处）
Text $g '渐近下限 0.95（加速贴近、永不到达）' (Font 14 $true) $cLate ([float]($px0 + 18)) ([float]((Y 0.95) + 14))
TextRight $g '渐近下限 0.90（加速贴近、永不到达）' (Font 14 $true) $cEarly ([float]($px0 + $pw - 18)) ([float]((Y 0.90) + 12))

TextCenter $g '按键时机偏差 Δ（ms）　← 偏晚　｜　偏早 →' (Font 15 $false) $cGray ([float]($px0 + $pw / 2)) ([float]($pt0 + $ph + 38))

# 底部公式
Text $g '统一单函数：' (Font 16 $true) $cWhite 58 818
Text $g 'w(Δ) = 200 − 40·tanh(Δ/25)　　L(Δ) = 0.925 − 0.025·tanh(Δ/25)' (Font 16 $false) $cGold 186 816
Text $g 't(Δ) = Δ / w(Δ)　　P(Δ) = L(Δ) + (1.10 − L(Δ)) · exp( −t(Δ)² − 1.5·t(Δ)⁴ )' (Font 16 $false) $cGold 58 858
Text $g 'Δ 单位 ms；L 为左右渐近下限（偏晚 0.95 / 偏早 0.90）；w 为左右尺度（偏晚 240 / 偏早 160）；1.5 让尾部更平稳地贴近下限；不再用 clamp，无任何水平截断段。' (Font 13 $false) $cGray2 58 906

$bmp.Save($outPath, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $bmp.Dispose()
Write-Output ("已生成：" + $outPath)
