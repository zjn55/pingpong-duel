# ===========================================================================
# gen_avatars.ps1 —— 生成 8 张「黄脸表情」头像（透明底、圆形脸）+ 小白球贴图
#
# 为什么要程序画而不是找图：
#   1) 8 张必须风格完全一致（同一套渐变、同一套眼睛/嘴），找图很难凑齐；
#   2) 必须是「圆形脸 + 四角完全透明」，人物脸上那张是「球面贴片」，
#      采样的是图里内切圆那圈，边缘必须是黄脸本体而不是透明，否则会出现黑边；
#   3) 自己画没有版权问题（资源说明文档里写清楚即可）。
#
# 输出：源代码\assets\avatars\av0..av7.png（512→256 重采样，抗锯齿）
#      源代码\assets\ui\m_ball.png（白球 + 黑底，运行时用加色混合染色）
# ===========================================================================
Add-Type -AssemblyName System.Drawing

$root    = "D:\Projects\AI\乒乓对决\源代码\assets"
$outDir  = "$root\avatars"
$uiDir   = "$root\ui"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$S = 512                       # 先按 512 画，最后缩到 256，边缘更干净
$C = 256                       # 脸心
$R = 250                       # 脸半径（内切圆 256，留 6 像素给描边）

function New-FacePath {
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $p.AddEllipse($C - $R, $C - $R, 2 * $R, 2 * $R)
    return $p
}

# 眼睛：实心椭圆
function Draw-Eye {
    param($g, [float]$x, [float]$y, [float]$w, [float]$h)
    $b = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 74, 49, 18))
    $g.FillEllipse($b, $x, $y, $w, $h)
    $b.Dispose()
}

# 眼睛：向上弯的弧（笑成一条缝 / 眯眼）
function Draw-EyeArcUp {
    param($g, [float]$x, [float]$y, [float]$w, [float]$h)
    $p = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 74, 49, 18), 13)
    $p.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $p.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $g.DrawArc($p, $x, $y, $w, $h, 200, 140)
    $p.Dispose()
}

# 眼睛：向下弯的弧（委屈 / 哭）
function Draw-EyeArcDown {
    param($g, [float]$x, [float]$y, [float]$w, [float]$h)
    $p = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 74, 49, 18), 13)
    $p.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $p.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $g.DrawArc($p, $x, $y, $w, $h, 20, 140)
    $p.Dispose()
}

function Draw-Face {
    param($g, [string]$kind)

    # ---- 脸底：径向渐变（左上偏亮，像 emoji 那种柔光）----
    $path = New-FacePath
    $brush = New-Object System.Drawing.Drawing2D.PathGradientBrush($path)
    $brush.CenterPoint = New-Object System.Drawing.PointF(196, 184)
    $brush.CenterColor = [System.Drawing.Color]::FromArgb(255, 255, 236, 158)
    $brush.SurroundColors = @([System.Drawing.Color]::FromArgb(255, 238, 160, 26))
    $g.FillPath($brush, $path)
    $brush.Dispose()

    # 左上高光
    $hb = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(58, 255, 255, 255))
    $g.FillEllipse($hb, 116, 84, 156, 96)
    $hb.Dispose()

    # 描边
    $ring = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 205, 131, 16), 7)
    $g.DrawEllipse($ring, $C - $R, $C - $R, 2 * $R, 2 * $R)
    $ring.Dispose()

    # 嘴/眼的画笔
    $mouth = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 104, 58, 22), 16)
    $mouth.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $mouth.EndCap = [System.Drawing.Drawing2D.LineCap]::Round

    if ($kind -eq "smile") {
        Draw-Eye $g 146 176 48 60
        Draw-Eye $g 318 176 48 60
        $g.DrawArc($mouth, 152, 246, 208, 176, 18, 144)
    }
    elseif ($kind -eq "laugh") {
        Draw-EyeArcUp $g 140 190 64 46
        Draw-EyeArcUp $g 308 190 64 46
        # 张嘴：半圆 + 舌头（先设裁剪，舌头不会溢出嘴角）
        $mp = New-Object System.Drawing.Drawing2D.GraphicsPath
        $mp.AddArc(152, 240, 208, 210, 0, 180)
        $mp.CloseFigure()
        $g.FillPath((New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 96, 50, 28))), $mp)
        $g.SetClip($mp)
        $tb = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 232, 96, 118))
        $g.FillEllipse($tb, 196, 356, 120, 96)
        $g.ResetClip()
        $tb.Dispose()
        $mp.Dispose()
    }
    elseif ($kind -eq "cry") {
        Draw-EyeArcDown $g 140 168 64 46
        Draw-EyeArcDown $g 308 168 64 46
        # 两滴眼泪
        $tb = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 92, 176, 232))
        $g.FillEllipse($tb, 146, 214, 40, 56)
        $g.FillEllipse($tb, 326, 214, 40, 56)
        $tb.Dispose()
        # 嘴角往下
        $g.DrawArc($mouth, 172, 330, 168, 130, 202, 136)
    }
    elseif ($kind -eq "angry") {
        # 斜眉
        $bp = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 96, 52, 20), 17)
        $bp.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
        $bp.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
        $g.DrawLine($bp, 128, 150, 214, 186)
        $g.DrawLine($bp, 384, 150, 298, 186)
        $bp.Dispose()
        Draw-Eye $g 156 200 44 44
        Draw-Eye $g 312 200 44 44
        $g.DrawArc($mouth, 176, 320, 160, 120, 202, 136)
    }
    elseif ($kind -eq "wow") {
        # 睁大的眼：白圈 + 深色瞳
        $wb = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 255, 255, 245))
        $g.FillEllipse($wb, 132, 158, 76, 90)
        $g.FillEllipse($wb, 304, 158, 76, 90)
        $wb.Dispose()
        Draw-Eye $g 156 186 40 46
        Draw-Eye $g 316 186 40 46
        # O 型嘴
        $ob = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 96, 50, 28))
        $g.FillEllipse($ob, 214, 286, 84, 116)
        $ob.Dispose()
    }
    elseif ($kind -eq "cool") {
        # 墨镜：两块圆角镜片 + 中间鼻梁，别用弧线拼（会糊成一条黑杠）
        $lens = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 32, 30, 36))
        $lr = New-Object System.Drawing.Drawing2D.GraphicsPath
        $lr.AddArc(108, 162, 132, 96, 90, 180)
        $lr.AddArc(140, 162, 68, 96, 270, 180)
        $lr.CloseFigure()
        $g.FillPath($lens, $lr)
        $lr.Dispose()

        $rr = New-Object System.Drawing.Drawing2D.GraphicsPath
        $rr.AddArc(272, 162, 132, 96, 270, 180)
        $rr.AddArc(304, 162, 68, 96, 90, 180)
        $rr.CloseFigure()
        $g.FillPath($lens, $rr)
        $rr.Dispose()

        $bridge = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 32, 30, 36), 14)
        $g.DrawLine($bridge, 236, 194, 276, 194)
        $bridge.Dispose()
        $lens.Dispose()

        # 镜片反光
        $gb = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(88, 255, 255, 255))
        $g.FillEllipse($gb, 128, 178, 44, 24)
        $g.FillEllipse($gb, 292, 178, 44, 24)
        $gb.Dispose()
        # 歪嘴笑
        $g.DrawArc($mouth, 168, 292, 176, 120, 20, 110)
    }
    elseif ($kind -eq "tongue") {
        Draw-EyeArcUp $g 140 190 64 46
        Draw-Eye $g 312 176 48 60
        # 嘴：一条下弯的弧，舌头从正中间垂下来
        $m2 = New-Object System.Drawing.Drawing2D.GraphicsPath
        $m2.AddArc(168, 268, 176, 140, 20, 140)
        $g.DrawPath($mouth, $m2)
        $m2.Dispose()

        $tb = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 238, 110, 128))
        $g.FillEllipse($tb, 214, 330, 84, 74)
        $tl = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 196, 74, 94), 5)
        $g.DrawLine($tl, 232, 352, 232, 392)
        $tl.Dispose()
        $tb.Dispose()
    }
    elseif ($kind -eq "love") {
        # 爱心眼：两个圆 + 三角形尖，整体约 78 宽，比眼睛稍大
        $hb2 = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 228, 54, 72))
        foreach ($hx in @(140, 300)) {
            $g.FillEllipse($hb2, $hx, 160, 46, 46)
            $g.FillEllipse($hb2, $hx + 34, 160, 46, 46)
            $pts = @(
                (New-Object System.Drawing.PointF(($hx - 2), 192)),
                (New-Object System.Drawing.PointF(($hx + 82), 192)),
                (New-Object System.Drawing.PointF(($hx + 40), 250))
            )
            $g.FillPolygon($hb2, $pts)
        }
        $hb2.Dispose()
        $g.DrawArc($mouth, 162, 268, 188, 156, 18, 144)
    }

    $mouth.Dispose()
}

$kinds = @("smile", "laugh", "cry", "angry", "wow", "cool", "tongue", "love")

for ($i = 0; $i -lt $kinds.Count; $i++) {
    $big = New-Object System.Drawing.Bitmap($S, $S, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($big)
    $g.Clear([System.Drawing.Color]::Transparent)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    Draw-Face $g $kinds[$i]
    $g.Dispose()

    $small = New-Object System.Drawing.Bitmap(256, 256, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g2 = [System.Drawing.Graphics]::FromImage($small)
    $g2.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g2.DrawImage($big, 0, 0, 256, 256)
    $g2.Dispose()
    $small.Save("$outDir\av$i.png", [System.Drawing.Imaging.ImageFormat]::Png)
    $small.Dispose()
    $big.Dispose()
    Write-Output ("av{0}.png -> {1}" -f $i, $kinds[$i])
}

# ---------------------------------------------------------------------------
# 菜单左上角「滚过去的小球」：白色小球 + 黑底（黑底在加色混合下等于透明，
# 运行时用 drawHudImageColored 染成玩家选的球色）
# ---------------------------------------------------------------------------
$bs = 128
$bmp = New-Object System.Drawing.Bitmap($bs, $bs, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.Clear([System.Drawing.Color]::Black)
$g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
$p = New-Object System.Drawing.Drawing2D.GraphicsPath
$p.AddEllipse(10, 10, $bs - 20, $bs - 20)
$br = New-Object System.Drawing.Drawing2D.PathGradientBrush($p)
$br.CenterPoint = New-Object System.Drawing.PointF(48, 44)
$br.CenterColor = [System.Drawing.Color]::FromArgb(255, 255, 255, 255)
$br.SurroundColors = @([System.Drawing.Color]::FromArgb(255, 138, 138, 132))
$g.FillPath($br, $p)
$br.Dispose()
$p.Dispose()
$g.Dispose()
$bmp.Save("$uiDir\m_ball.png", [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
Write-Output "m_ball.png -> 128x128"

# ---------------------------------------------------------------------------
# 拼一张预览图（8 个头像一行，深灰底），方便一眼看全
# ---------------------------------------------------------------------------
$sheetW = 8 * 132
$sheet = New-Object System.Drawing.Bitmap($sheetW, 140, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
$gs = [System.Drawing.Graphics]::FromImage($sheet)
$gs.Clear([System.Drawing.Color]::FromArgb(255, 40, 44, 50))
for ($i = 0; $i -lt 8; $i++) {
    $img = [System.Drawing.Image]::FromFile("$outDir\av$i.png")
    $gs.DrawImage($img, 2 + $i * 132, 6, 128, 128)
    $img.Dispose()
}
$gs.Dispose()
$sheet.Save("$outDir\_预览.png", [System.Drawing.Imaging.ImageFormat]::Png)
$sheet.Dispose()
Write-Output "预览图：assets\avatars\_预览.png"

# ---------------------------------------------------------------------------
# AI 难度头像：ai0..ai4.png（圆牌 + 对应难度的文字：入门 / 简单 / 普通 / 困难 / 大师）
# 单机对局里贴到 AI 木偶人脸上，替换原来的表情包；和玩家可选的表情头像是同一套圆片规格
# （256x256 透明底、脸心 256、半径 250），球面贴片采样时边缘不会出现黑边。
# ---------------------------------------------------------------------------
$aiLevels = @(
    @{ file = "ai0.png"; text = "入门"; c0 = @(150, 232, 166); c1 = @(46, 152, 84);  ring = @(28, 112, 60) },
    @{ file = "ai1.png"; text = "简单"; c0 = @(148, 226, 238); c1 = @(38, 142, 176); ring = @(24, 102, 132) },
    @{ file = "ai2.png"; text = "普通"; c0 = @(150, 190, 255); c1 = @(46, 98, 214);  ring = @(30, 68, 160) },
    @{ file = "ai3.png"; text = "困难"; c0 = @(255, 204, 132); c1 = @(226, 118, 28);  ring = @(164, 78, 14) },
    @{ file = "ai4.png"; text = "大师"; c0 = @(224, 168, 255); c1 = @(138, 54, 196); ring = @(92, 32, 138) }
)

foreach ($lv in $aiLevels) {
    $big = New-Object System.Drawing.Bitmap($S, $S, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($big)
    $g.Clear([System.Drawing.Color]::Transparent)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAlias

    # 圆牌底：径向渐变（左上偏亮）+ 左上高光 + 描边
    $path = New-FacePath
    $brush = New-Object System.Drawing.Drawing2D.PathGradientBrush($path)
    $brush.CenterPoint = New-Object System.Drawing.PointF(196, 184)
    $brush.CenterColor = [System.Drawing.Color]::FromArgb(255, $lv.c0[0], $lv.c0[1], $lv.c0[2])
    $brush.SurroundColors = @([System.Drawing.Color]::FromArgb(255, $lv.c1[0], $lv.c1[1], $lv.c1[2]))
    $g.FillPath($brush, $path)
    $brush.Dispose()

    $hb = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(46, 255, 255, 255))
    $g.FillEllipse($hb, 116, 84, 156, 96)
    $hb.Dispose()

    $ringPen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, $lv.ring[0], $lv.ring[1], $lv.ring[2]), 10)
    $g.DrawEllipse($ringPen, $C - $R + 5, $C - $R + 5, 2 * $R - 10, 2 * $R - 10)
    $ringPen.Dispose()

    # 难度文字：深色描边 + 白色粗体，居中铺满圆牌中间（贴到球面脸上也清楚）
    $font = New-Object System.Drawing.Font("Microsoft YaHei", 172, [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
    $sf = New-Object System.Drawing.StringFormat
    $sf.Alignment = [System.Drawing.StringAlignment]::Center
    $sf.LineAlignment = [System.Drawing.StringAlignment]::Center
    $rect = New-Object System.Drawing.RectangleF(26, 20, 460, 460)
    $outline = [System.Drawing.Color]::FromArgb(210, 22, 26, 36)
    foreach ($off in @(@(-7,0), @(7,0), @(0,-7), @(0,7), @(-5,-5), @(5,5), @(-5,5), @(5,-5))) {
        $ob = New-Object System.Drawing.SolidBrush($outline)
        $r2 = New-Object System.Drawing.RectangleF((26 + $off[0]), (20 + $off[1]), 460, 460)
        $g.DrawString($lv.text, $font, $ob, $r2, $sf)
        $ob.Dispose()
        $r2 = $null
    }
    $wb = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::White)
    $g.DrawString($lv.text, $font, $wb, $rect, $sf)
    $wb.Dispose()
    $font.Dispose()
    $sf.Dispose()
    $path.Dispose()
    $g.Dispose()

    $small = New-Object System.Drawing.Bitmap(256, 256, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g2 = [System.Drawing.Graphics]::FromImage($small)
    $g2.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g2.DrawImage($big, 0, 0, 256, 256)
    $g2.Dispose()
    # 球面贴片（Meshes::newFaceCap）的 UV 从正面看是左右镜像的：
    # 表情包左右对称看不出来，文字会变成反字，所以这里先把图水平翻转再存
    $small.RotateFlip([System.Drawing.RotateFlipType]::RotateNoneFlipX)
    $small.Save("$outDir\$($lv.file)", [System.Drawing.Imaging.ImageFormat]::Png)
    $small.Dispose()
    $big.Dispose()
    Write-Output ("{0} -> {1}" -f $lv.file, $lv.text)
}