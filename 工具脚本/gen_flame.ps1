Add-Type -AssemblyName System.Drawing

# ---------------------------------------------------------------------------
# 生成「火焰」贴图：黑底 + 白黄橙红渐变的不规则火舌
# 程序里用加色混合贴到屏幕上，黑的地方等于透明，所以火苗能直接烧在数字上。
# 纯 PowerShell 实现（LockBits 直接改像素，避免 Add-Type 的程序集引用问题）
# ---------------------------------------------------------------------------
$outDir = "D:\Projects\AI\乒乓对决\源代码\assets\ui"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

function Get-Hash([int]$x, [int]$y, [int]$s) {
    $h = [int64]($x * 374761393) + [int64]($y * 668265263) + [int64]($s * 1442695041)
    $h = $h -band 0x7FFFFFFF
    $h = (($h -shr 13) -bxor $h) * 1274126177
    $h = $h -band 0x7FFFFFFF
    $h = ($h -shr 16) -bxor $h
    $h = $h -band 0x7FFFFFFF
    return [float]($h / 2147483647.0)
}

function Get-Noise([float]$x, [float]$y, [int]$s) {
    $ix = [int][Math]::Floor($x); $iy = [int][Math]::Floor($y)
    $fx = $x - $ix; $fy = $y - $iy
    $fx = $fx * $fx * (3 - 2 * $fx)
    $fy = $fy * $fy * (3 - 2 * $fy)
    $a = Get-Hash $ix $iy $s
    $b = Get-Hash ($ix + 1) $iy $s
    $c = Get-Hash $ix ($iy + 1) $s
    $d = Get-Hash ($ix + 1) ($iy + 1) $s
    $top = $a * (1 - $fx) + $b * $fx
    $bot = $c * (1 - $fx) + $d * $fx
    return $top * (1 - $fy) + $bot * $fy
}

function Get-Fbm([float]$x, [float]$y, [int]$s) {
    $v = 0.0; $amp = 0.5; $f = 1.0
    for ($i = 0; $i -lt 4; $i++) {
        $v += (Get-Noise ($x * $f) ($y * $f) ($s + $i * 37)) * $amp
        $amp *= 0.5
        $f *= 2.07
    }
    return $v
}

function New-Flame([string]$path, [int]$W, [int]$H, [int]$seed) {
    $bmp = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $rect = New-Object System.Drawing.Rectangle(0, 0, $W, $H)
    $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadWrite, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $stride = $data.Stride
    $bytes = New-Object byte[] ($stride * $H)
    [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $bytes, 0, $bytes.Length)

    for ($y = 0; $y -lt $H; $y++) {
        $t = [float]$y / ($H - 1)                     # 0 = 顶端，1 = 火根
        for ($x = 0; $x -lt $W; $x++) {
            $u = ([float]$x - ($W - 1) * 0.5) / (($W - 1) * 0.5)   # -1 左 / +1 右
            $taper = 0.05 + 0.95 * [Math]::Pow($t, 0.80)
            $wob = 1.0 + 0.16 * [Math]::Sin($t * 7.0 + $seed * 1.7) + 0.10 * [Math]::Sin($t * 17.0 + $seed * 2.3)
            $edge = 1.0 - [Math]::Pow([Math]::Abs($u) / ($taper * $wob), 1.7)

            $off = $y * $stride + $x * 4
            if ($edge -le 0) { $bytes[$off] = 0; $bytes[$off+1] = 0; $bytes[$off+2] = 0; $bytes[$off+3] = 255; continue }

            $n = Get-Fbm ($u * 3.6 + $seed * 3.3) ($t * 4.2 - $seed * 1.1) $seed
            $v = $edge * (0.42 + 0.85 * $n) * (0.45 + 0.75 * $t)
            if ($v -lt 0.34) { $bytes[$off] = 0; $bytes[$off+1] = 0; $bytes[$off+2] = 0; $bytes[$off+3] = 255; continue }

            $k = ($v - 0.34) / 0.62
            if ($k -gt 1) { $k = 1 }

            if ($k -lt 0.30)      { $p = $k / 0.30;            $r = 0.42 + 0.43 * $p; $g = 0.05 + 0.17 * $p; $b = 0.0 }
            elseif ($k -lt 0.58)  { $p = ($k - 0.30) / 0.28;   $r = 0.85 + 0.15 * $p; $g = 0.22 + 0.33 * $p; $b = 0.05 * $p }
            elseif ($k -lt 0.82)  { $p = ($k - 0.58) / 0.24;   $r = 1.0;               $g = 0.55 + 0.30 * $p; $b = 0.05 + 0.22 * $p }
            else                  { $p = ($k - 0.82) / 0.18;   $r = 1.0;               $g = 0.85 + 0.15 * $p; $b = 0.27 + 0.65 * $p }

            # 火根 / 火尖羽化：加色混合下把颜色整体乘 fade，等于亮度淡出，
            # 这样火根不会在数字上切出一条横线，也不会有一排「平底蜡烛」。
            # 火根一带额外往暗红压（绿蓝通道先掉），否则「亮白→黑」的过渡
            # 在双线性插值下会拉出一圈发青的白边。
            $fade = 1.0
            $ft = 1.0 - $t                       # 离火根的距离
            if ($ft -lt 0.16) { $fade = $ft / 0.16 }
            if ($t -lt 0.06)  { $fade = $fade * ($t / 0.06) }

            $warm = 0.0
            if ($ft -lt 0.26) { $warm = 1.0 - $ft / 0.26 }
            $r = $r * $fade
            $g = $g * $fade * (1.0 - 0.42 * $warm)
            $b = $b * $fade * (1.0 - 0.90 * $warm)

            $bytes[$off]   = [byte]([Math]::Min(255, [int]($b * 255)))
            $bytes[$off+1] = [byte]([Math]::Min(255, [int]($g * 255)))
            $bytes[$off+2] = [byte]([Math]::Min(255, [int]($r * 255)))
            $bytes[$off+3] = 255
        }
    }

    [System.Runtime.InteropServices.Marshal]::Copy($bytes, 0, $data.Scan0, $bytes.Length)
    $bmp.UnlockBits($data)
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
}

for ($i = 1; $i -le 4; $i++) {
    New-Flame "$outDir\m_flame$i.png" 96 120 ($i * 7 + 3)
    Write-Output ("m_flame{0}.png done" -f $i)
}