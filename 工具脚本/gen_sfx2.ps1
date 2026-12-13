# ===========================================================================
# gen_sfx2.ps1 —— 乒乓球音效（模态合成）
#
# 为什么要用「模态合成」而不是直接叠正弦：
#   乒乓球是空心薄壳球（40mm、2.7g），撞到东西时不是「一个音」，
#   而是几个特定频率的壳体模态同时被激发、各自以不同速度衰减，
#   再叠上被撞物体的低频弯曲模态（球台面板 ~150Hz、胶皮 ~200Hz）。
#   把这些模态分别用二阶谐振器跑一遍，得到的瞬态才是「哒 / 啪」，
#   而不是电子琴那样的「嘟」。
#
# 输出：
#   <源代码>\assets\sounds\{bounce,hit,step,round}.wav   ← 游戏实际用（默认取 A 版）
#   <工程根>\试听音效\*.wav                              ← 给你试听挑版本用的候选
#
# 用法：pwsh -NoProfile -File gen_sfx2.ps1
# ===========================================================================

$outDir   = "D:\Projects\AI\乒乓对决\源代码\assets\sounds"
$auditDir = "D:\Projects\AI\乒乓对决\试听音效"
New-Item -ItemType Directory -Force -Path $outDir   | Out-Null
New-Item -ItemType Directory -Force -Path $auditDir | Out-Null

$rate = 44100          # 合成用高采样率，写盘前再降到 22050
$rnd  = New-Object System.Random(2024150114)

# ---------------------------------------------------------------------------
# 短噪声激励：模拟「撞击瞬间」那一小段宽带能量
# 参数：n 采样数、tau 衰减时间常数（秒）
# ---------------------------------------------------------------------------
function New-Burst {
    param([int]$n, [double]$tau)
    $b = New-Object double[] $n
    for ($i = 0; $i -lt $n; $i++) {
        $t = $i / $rate
        $b[$i] = ($rnd.NextDouble() * 2.0 - 1.0) * [Math]::Exp(-$t / $tau)
    }
    return $b
}

# ---------------------------------------------------------------------------
# 把一个二阶谐振器（阻尼正弦）叠到输出上
# 参数：out 输出缓冲、exc 激励、freq 共振频率(Hz)、amp 幅度、tau 衰减时间常数(秒)
# 原理：y[n] = 2r·cos(w)·y[n-1] - r²·y[n-2] + x[n]，r = exp(-1/(tau·rate))
# ---------------------------------------------------------------------------
function Add-Mode {
    param([double[]]$out, [double[]]$exc, [double]$freq, [double]$amp, [double]$tau)
    $w  = 2.0 * [Math]::PI * $freq / $rate
    $r  = [Math]::Exp(-1.0 / ($tau * $rate))
    $c1 = 2.0 * $r * [Math]::Cos($w)
    $c2 = -$r * $r
    $y1 = 0.0
    $y2 = 0.0
    # 先单独跑一遍求峰值：谐振器增益 ≈ 1/(1-r)，长衰减的低频模态会被放大好几十倍，
    # 不归一化的话台板「咚」会盖掉球壳的「哒」，听感就完全错了。
    $tmp = New-Object double[] $out.Length
    $pk = 0.0
    for ($i = 0; $i -lt $out.Length; $i++) {
        $y = $c1 * $y1 + $c2 * $y2 + $exc[$i]
        $tmp[$i] = $y
        if ([Math]::Abs($y) -gt $pk) { $pk = [Math]::Abs($y) }
        $y2 = $y1
        $y1 = $y
    }
    if ($pk -lt 1e-12) { return }
    $g = $amp / $pk
    for ($i = 0; $i -lt $out.Length; $i++) { $out[$i] += $g * $tmp[$i] }
}

# ---------------------------------------------------------------------------
# 归一化 + 首尾淡入淡出，避免爆音
# 参数：buf 缓冲、peak 目标峰值、fadeIn 淡入采样数、fadeOut 淡出采样数
# ---------------------------------------------------------------------------
function Finish-Buffer {
    param([double[]]$buf, [double]$peak, [int]$fadeIn, [int]$fadeOut)
    $mx = 0.0
    foreach ($v in $buf) { if ([Math]::Abs($v) -gt $mx) { $mx = [Math]::Abs($v) } }
    if ($mx -le 1e-9) { return $buf }
    $g = $peak / $mx
    $n = $buf.Length
    for ($i = 0; $i -lt $n; $i++) {
        $buf[$i] = $buf[$i] * $g
        if ($i -lt $fadeIn) { $buf[$i] = $buf[$i] * ($i / $fadeIn) }
        $tail = $n - 1 - $i
        if ($tail -lt $fadeOut) { $buf[$i] = $buf[$i] * ($tail / $fadeOut) }
    }
    return $buf
}

# ---------------------------------------------------------------------------
# 写 wav（16 位 PCM、单声道、22050 Hz —— 和 Audio.cpp 的读入格式对齐）
# ---------------------------------------------------------------------------
function Write-Wav {
    param([string]$Path, [double[]]$Samples)
    $n = $Samples.Count
    $dataBytes = $n * 2
    $fs = [System.IO.File]::Create($Path)
    $bw = New-Object System.IO.BinaryWriter($fs)
    $bw.Write([char[]]"RIFF"); $bw.Write([int](36 + $dataBytes)); $bw.Write([char[]]"WAVE")
    $bw.Write([char[]]"fmt "); $bw.Write([int]16); $bw.Write([int16]1); $bw.Write([int16]1)
    $bw.Write([int]22050); $bw.Write([int](22050 * 2)); $bw.Write([int16]2); $bw.Write([int16]16)
    $bw.Write([char[]]"data"); $bw.Write([int]$dataBytes)
    foreach ($v in $Samples) {
        $x = [Math]::Max(-1.0, [Math]::Min(1.0, $v))
        $bw.Write([int16]([Math]::Round($x * 31000)))
    }
    $bw.Flush(); $bw.Close(); $fs.Close()
}

# ---------------------------------------------------------------------------
# 降采样到 22050（简单两点平均）
# ---------------------------------------------------------------------------
function Downsample {
    param([double[]]$buf)
    $n = [int]($buf.Length / 2)
    $o = New-Object double[] $n
    for ($i = 0; $i -lt $n; $i++) { $o[$i] = 0.5 * ($buf[$i * 2] + $buf[$i * 2 + 1]) }
    return $o
}

# ===========================================================================
# 1) 球落桌面 —— 三种表面对比
#    壳体模态：乒乓球薄壳的主模态大约在 2.4k~5k，衰减极快；
#    台面模态：18mm 台板的一阶弯曲 ~150Hz，衰减慢一点，给「咚」的厚度。
# ===========================================================================

function New-Bounce {
    param([double]$m1, [double]$m2, [double]$m3, [double]$m4, [double]$t1, [double]$t2,
          [double]$t3, [double]$t4, [double]$body, [double]$bt, [double]$bodyAmp,
          [double]$peak, [double]$dur, [double]$clickAmp)
    $n = [int]($rate * $dur)
    $out = New-Object double[] $n
    $exc = New-Burst $n 0.0011                     # 1.1ms 的极短撞击
    $exc2 = New-Burst $n 0.00045                   # 更短的一层，给「嗒」的锐度

    Add-Mode $out $exc  $m1 1.00 $t1
    Add-Mode $out $exc  $m2 0.78 $t2
    Add-Mode $out $exc  $m3 0.50 $t3
    Add-Mode $out $exc  $m4 0.26 $t4
    Add-Mode $out $exc  $body $bodyAmp $bt        # 台板低频
    Add-Mode $out $exc2 ($m1 * 1.55) $clickAmp 0.004   # 高频「刺」

    return (Finish-Buffer $out $peak 12 700)
}

$bounceA = New-Bounce -m1 2450 -m2 3480 -m3 4760 -m4 6650 -t1 0.020 -t2 0.014 `
    -t3 0.009 -t4 0.006 -body 168 -bt 0.052 -bodyAmp 0.50 -peak 0.80 -dur 0.20 -clickAmp 0.26
$bounceB = New-Bounce -m1 1780 -m2 2620 -m3 3820 -m4 5200 -t1 0.022 -t2 0.015 `
    -t3 0.010 -t4 0.006 -body 128 -bt 0.070 -bodyAmp 0.70 -peak 0.80 -dur 0.22 -clickAmp 0.18
$bounceC = New-Bounce -m1 3120 -m2 4460 -m3 6050 -m4 7900 -t1 0.016 -t2 0.011 `
    -t3 0.007 -t4 0.005 -body 215 -bt 0.040 -bodyAmp 0.35 -peak 0.80 -dur 0.17 -clickAmp 0.34

# ===========================================================================
# 2) 球撞胶皮 —— 胶皮吸掉高频，声音比落桌闷、比落桌短
# ===========================================================================

function New-Hit {
    param([double]$m1, [double]$m2, [double]$m3, [double]$t1, [double]$t2, [double]$t3,
          [double]$body, [double]$bt, [double]$bodyAmp, [double]$noiseAmp,
          [double]$peak, [double]$dur)
    $n = [int]($rate * $dur)
    $out = New-Object double[] $n
    $exc = New-Burst $n 0.0022                     # 胶皮垫了一下，撞击不像落桌那么瞬时
    $excN = New-Burst $n 0.0035                    # 橡胶的「噗」噪声

    Add-Mode $out $exc  $m1 1.00 $t1
    Add-Mode $out $exc  $m2 0.72 $t2
    Add-Mode $out $exc  $m3 0.40 $t3
    Add-Mode $out $exc  $body $bodyAmp $bt

    for ($i = 0; $i -lt $n; $i++) { $out[$i] += $noiseAmp * $excN[$i] * 0.35 }

    return (Finish-Buffer $out $peak 14 600)
}

$hitA = New-Hit -m1 640 -m2 1080 -m3 1620 -t1 0.028 -t2 0.020 -t3 0.013 `
    -body 235 -bt 0.042 -bodyAmp 0.55 -noiseAmp 0.55 -peak 0.82 -dur 0.18
$hitB = New-Hit -m1 930 -m2 1480 -m3 2240 -t1 0.021 -t2 0.015 -t3 0.010 `
    -body 265 -bt 0.036 -bodyAmp 0.45 -noiseAmp 0.70 -peak 0.82 -dur 0.16
$hitC = New-Hit -m1 1120 -m2 1850 -m3 2780 -t1 0.017 -t2 0.012 -t3 0.008 `
    -body 205 -bt 0.048 -bodyAmp 0.60 -noiseAmp 0.95 -peak 0.84 -dur 0.17

# ===========================================================================
# 3) 脚步 —— 很轻的一下，鞋底蹭地板
# ===========================================================================
$n = [int]($rate * 0.10)
$step = New-Object double[] $n
$e1 = New-Burst $n 0.006
$e2 = New-Burst $n 0.030
Add-Mode $step $e2 92  1.00 0.045
Add-Mode $step $e2 148 0.45 0.030
for ($i = 0; $i -lt $n; $i++) { $step[$i] += 0.22 * $e1[$i] }
$step = Finish-Buffer $step 0.28 30 900

# ===========================================================================
# 4) 回合开始 —— 两声很轻的木琴式提示音（C6 → G6）
# ===========================================================================
$n = [int]($rate * 0.55)
$round = New-Object double[] $n
foreach ($note in @(@(0.00, 1046.5), @(0.16, 1568.0))) {
    $start = [int]($note[0] * $rate)
    $f = $note[1]
    for ($i = $start; $i -lt $n; $i++) {
        $t = ($i - $start) / $rate
        $env = [Math]::Exp(-$t / 0.085) * (1.0 - [Math]::Exp(-$t / 0.002))
        $s1 = [Math]::Sin(2 * [Math]::PI * $f * $t)
        $s2 = [Math]::Sin(2 * [Math]::PI * $f * 2.0 * $t)
        $s3 = [Math]::Sin(2 * [Math]::PI * $f * 3.0 * $t)
        $round[$i] += 0.55 * $env * ($s1 + 0.22 * $s2 + 0.08 * $s3)
    }
}
$round = Finish-Buffer $round 0.55 20 1200

# ===========================================================================
# 写盘
# ===========================================================================
Write-Wav "$auditDir\落桌_A_清脆.wav"     (Downsample $bounceA)
Write-Wav "$auditDir\落桌_B_木质.wav"     (Downsample $bounceB)
Write-Wav "$auditDir\落桌_C_高频脆.wav"   (Downsample $bounceC)
Write-Wav "$auditDir\击球_A_胶皮闷.wav"   (Downsample $hitA)
Write-Wav "$auditDir\击球_B_中等.wav"     (Downsample $hitB)
Write-Wav "$auditDir\击球_C_扣杀脆.wav"   (Downsample $hitC)
Write-Wav "$auditDir\脚步_轻.wav"         (Downsample $step)
Write-Wav "$auditDir\回合开始.wav"        (Downsample $round)

# 游戏默认先用 A 版（挑好了再改这两行重跑）
Write-Wav "$outDir\bounce.wav" (Downsample $bounceA)
Write-Wav "$outDir\hit.wav"    (Downsample $hitA)
Write-Wav "$outDir\step.wav"   (Downsample $step)
Write-Wav "$outDir\round.wav"  (Downsample $round)

Write-Output "试听目录：$auditDir"
Write-Output "游戏音效：$outDir"