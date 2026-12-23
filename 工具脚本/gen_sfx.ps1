# ===========================================================================
# gen_sfx.ps1 —— 生成乒乓球小游戏用到的 4 个音效（16 位 PCM 单声道 22050 Hz）
#
# 为什么要脚本生成：作业要求写「资源使用说明」，自己合成的声音来源清楚、
# 不涉及版权；参数改了重跑本脚本即可，二进制 wav 也随工程一起提交。
#
# 输出：<源代码>\assets\sounds\{hit,bounce,step,round}.wav
# 用法：pwsh -NoProfile -File gen_sfx.ps1
# ===========================================================================

$outDir = "D:\Projects\AI\乒乓对决\源代码\assets\sounds"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$rate = 22050

# 写一个 wav：$samples 是 [-1,1] 的浮点数组
function Write-Wav {
    param([string]$Path, [double[]]$Samples)

    $n = $Samples.Count
    $dataBytes = $n * 2
    $fs = [System.IO.File]::Create($Path)
    $bw = New-Object System.IO.BinaryWriter($fs)

    # RIFF 头
    $bw.Write([char[]]"RIFF")
    $bw.Write([int](36 + $dataBytes))
    $bw.Write([char[]]"WAVE")
    $bw.Write([char[]]"fmt ")
    $bw.Write([int]16)               # fmt 块长度
    $bw.Write([int16]1)              # PCM
    $bw.Write([int16]1)              # 单声道
    $bw.Write([int]$rate)            # 采样率
    $bw.Write([int]($rate * 2))      # 每秒字节数
    $bw.Write([int16]2)              # 块对齐
    $bw.Write([int16]16)             # 位深
    $bw.Write([char[]]"data")
    $bw.Write([int]$dataBytes)

    foreach ($v in $Samples) {
        $x = [Math]::Max(-1.0, [Math]::Min(1.0, $v))
        $bw.Write([int16]([Math]::Round($x * 32000)))
    }
    $bw.Flush()
    $bw.Close()
    $fs.Close()
    Write-Output ("{0}  {1} 个采样  {2:N2} 秒" -f (Split-Path $Path -Leaf), $n, ($n / $rate))
}

$rnd = New-Object System.Random(2024150114)

# ---- 1) 击球「啪」：噪声爆点 + 420Hz 木质感基音，快速衰减 ----
$n = [int]($rate * 0.13)
$hit = New-Object double[] $n
for ($i = 0; $i -lt $n; $i++) {
    $t = $i / $rate
    $noise = ($rnd.NextDouble() * 2.0 - 1.0)
    $body = [Math]::Sin(2 * [Math]::PI * 420.0 * $t)
    $bump = [Math]::Sin(2 * [Math]::PI * 150.0 * $t)
    $env = [Math]::Exp(-$t * 45.0)
    $hit[$i] = (0.55 * $noise + 0.45 * $body + 0.30 * $bump) * $env * 0.95
}
Write-Wav "$outDir\hit.wav" $hit

# ---- 1b) 三档击球声：轻档闷而轻 / 中档标准清脆 / 重档更亮更响更有爆发 ----
# 轻档：球拍轻轻碰球，音高低（260Hz + 120Hz）、噪声少、衰减快，音量也小
$n = [int]($rate * 0.10)
$hitLight = New-Object double[] $n
for ($i = 0; $i -lt $n; $i++) {
    $t = $i / $rate
    $noise = ($rnd.NextDouble() * 2.0 - 1.0)
    $body = [Math]::Sin(2 * [Math]::PI * 260.0 * $t)
    $bump = [Math]::Sin(2 * [Math]::PI * 120.0 * $t)
    $env = [Math]::Exp(-$t * 62.0)
    $hitLight[$i] = (0.28 * $noise + 0.55 * $body + 0.42 * $bump) * $env * 0.70
}
Write-Wav "$outDir\hit_light.wav" $hitLight

# 中档：标准「啪」——噪声爆点 + 420Hz 木质感基音 + 150Hz 低频，与原 hit 同一路风格
$n = [int]($rate * 0.13)
$hitMid = New-Object double[] $n
for ($i = 0; $i -lt $n; $i++) {
    $t = $i / $rate
    $noise = ($rnd.NextDouble() * 2.0 - 1.0)
    $body = [Math]::Sin(2 * [Math]::PI * 420.0 * $t)
    $bump = [Math]::Sin(2 * [Math]::PI * 150.0 * $t)
    $env = [Math]::Exp(-$t * 45.0)
    $hitMid[$i] = (0.55 * $noise + 0.45 * $body + 0.30 * $bump) * $env * 0.95
}
Write-Wav "$outDir\hit_mid.wav" $hitMid

# 重档：发力抽击——更亮的 620Hz 基音 + 1050Hz 脆音 + 强噪声爆点 + 低频冲击，余振略长
$n = [int]($rate * 0.17)
$hitHeavy = New-Object double[] $n
for ($i = 0; $i -lt $n; $i++) {
    $t = $i / $rate
    $noise = ($rnd.NextDouble() * 2.0 - 1.0)
    $body = [Math]::Sin(2 * [Math]::PI * 620.0 * $t)
    $bright = [Math]::Sin(2 * [Math]::PI * 1050.0 * $t)
    $bump = [Math]::Sin(2 * [Math]::PI * 135.0 * $t)
    $env = [Math]::Exp(-$t * 34.0)
    $crack = [Math]::Exp(-$t * 150.0)
    $hitHeavy[$i] = (0.85 * $noise * $crack + 0.50 * $body + 0.28 * $bright + 0.42 * $bump) * $env * 1.05
}
Write-Wav "$outDir\hit_heavy.wav" $hitHeavy

# ---- 2) 球落桌「嗒」：高频短促、频率下滑 ----
$n = [int]($rate * 0.10)
$bounce = New-Object double[] $n
$phase = 0.0
for ($i = 0; $i -lt $n; $i++) {
    $t = $i / $rate
    $f = 1300.0 * [Math]::Exp(-$t * 12.0) + 380.0       # 1300Hz 往下掉到 380Hz
    $phase += 2 * [Math]::PI * $f / $rate
    $env = [Math]::Exp(-$t * 55.0)
    $click = ($rnd.NextDouble() * 2.0 - 1.0) * [Math]::Exp(-$t * 160.0)
    $bounce[$i] = (0.75 * [Math]::Sin($phase) + 0.35 * $click) * $env * 0.9
}
Write-Wav "$outDir\bounce.wav" $bounce

# ---- 3) 脚步「咚」：很低的闷响，音量和时值都小（不能吵） ----
$n = [int]($rate * 0.07)
$step = New-Object double[] $n
for ($i = 0; $i -lt $n; $i++) {
    $t = $i / $rate
    $env = [Math]::Exp(-$t * 60.0)
    $low = [Math]::Sin(2 * [Math]::PI * 120.0 * $t)
    $noise = ($rnd.NextDouble() * 2.0 - 1.0) * [Math]::Exp(-$t * 120.0)
    $step[$i] = (0.85 * $low + 0.15 * $noise) * $env * 0.55
}
Write-Wav "$outDir\step.wav" $step

# ---- 4) 回合开始：两声递进的提示音（660Hz → 990Hz）----
$n = [int]($rate * 0.42)
$round = New-Object double[] $n
for ($i = 0; $i -lt $n; $i++) {
    $t = $i / $rate
    if ($t -lt 0.18) {
        # 第一声
        $u = $t / 0.18
        $env = [Math]::Sin([Math]::PI * $u) * 0.7
        $round[$i] = [Math]::Sin(2 * [Math]::PI * 660.0 * $t) * $env * 0.55
    }
    elseif ($t -lt 0.40) {
        # 第二声（高一点，更长）
        $u = ($t - 0.20) / 0.20
        $env = [Math]::Sin([Math]::PI * [Math]::Max(0.0, [Math]::Min(1.0, $u))) * 0.8
        $round[$i] = [Math]::Sin(2 * [Math]::PI * 990.0 * $t) * $env * 0.55
    }
}
Write-Wav "$outDir\round.wav" $round

Write-Output "全部音效已生成到：$outDir"