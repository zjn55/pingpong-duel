# ===========================================================================
# build_sfx_real.ps1 —— 从真实录音里切出乒乓球音效
#
# 来源（全部免费、可商用，不需要署名）：
#   · BigSoundBank  https://bigsoundbank.com/ping-pong-ball-bounce-{1..4}-s223{6..9}.html
#     CC0 公共领域，作者 Joseph SARDIN，48 kHz / 24 bit / 单声道
#   · Orange Free Sounds  https://www.orangefreesounds.com/?s=ping+pong
#     Free for commercial use
#
# 思路：
#   下载到的是「球落地后连续衰减弹跳」的整段素材（5~6 秒里十几次弹跳）。
#   先扫能量包络找出每一次弹跳的起音时刻，再切出**最响的一次**（240 ms），
#   归一化 + 首尾淡入淡出，就得到一声干净的「哒」。
#
#   球拍击球声免费库里没有 CC0 素材，所以用同一段真实录音派生：
#   胶皮吸收高频 → 低通 + 整体降调（壳体的高频模态往下移、撞击更「闷」），
#   再按力度分三档（闷 / 中 / 脆）。
#
# 输出：
#   <工程根>\试听音效\落桌_real_1..5.wav      钢琴? 不，是球落桌的 5 个真实变体
#   <工程根>\试听音效\击球_real_A..C.wav      由录音派生的球拍击球
#   游戏实际使用：<源代码>\assets\sounds\{bounce,hit}.wav
#
# 用法：pwsh -NoProfile -File build_sfx_real.ps1
# ===========================================================================

$ff      = 'D:\Dev\Libs\ffmpeg\bin\ffmpeg.exe'
$root    = 'D:\Projects\AI\乒乓对决'
$rawDir  = "$root\素材音效_原始"
$audit   = "$root\试听音效"
$sndDir  = "$root\源代码\assets\sounds"
$rate    = 22050

New-Item -ItemType Directory -Force -Path $audit  | Out-Null
New-Item -ItemType Directory -Force -Path $sndDir | Out-Null

# ---------------------------------------------------------------------------
# 把任意音频解成 22050 Hz / 单声道 / double 数组
# 参数：path —— string，源文件；filters —— string，可选 ffmpeg -af 滤镜链
# ---------------------------------------------------------------------------
function Read-Pcm([string]$path, [string]$filters = '')
{
    $tmp = Join-Path $env:TEMP ("sfx_" + [guid]::NewGuid().ToString('N') + ".pcm")
    $args = @('-y', '-loglevel', 'error', '-i', $path)
    if ($filters -ne '') { $args += @('-af', $filters) }
    $args += @('-ac', '1', '-ar', "$rate", '-f', 's16le', $tmp)
    & $ff @args
    $b = [System.IO.File]::ReadAllBytes($tmp)
    Remove-Item $tmp -Force
    $n = [int]($b.Length / 2)
    $s = New-Object double[] $n
    for ($i = 0; $i -lt $n; $i++) { $s[$i] = [BitConverter]::ToInt16($b, $i * 2) / 32768.0 }
    return $s
}

# ---------------------------------------------------------------------------
# 写标准 44 字节头的 wav（16 bit / 单声道 / 22050 Hz），和 Audio.cpp 的读法对齐
# 参数：path —— string，输出路径；samples —— double[]，-1~1
# ---------------------------------------------------------------------------
function Write-Wav([string]$path, [double[]]$samples)
{
    $n = $samples.Count
    $dataBytes = $n * 2
    $fs = [System.IO.File]::Create($path)
    $bw = New-Object System.IO.BinaryWriter($fs)
    $bw.Write([char[]]"RIFF"); $bw.Write([int](36 + $dataBytes)); $bw.Write([char[]]"WAVE")
    $bw.Write([char[]]"fmt "); $bw.Write([int]16); $bw.Write([int16]1); $bw.Write([int16]1)
    $bw.Write([int]$rate); $bw.Write([int]($rate * 2)); $bw.Write([int16]2); $bw.Write([int16]16)
    $bw.Write([char[]]"data"); $bw.Write([int]$dataBytes)
    foreach ($v in $samples) {
        $x = [Math]::Max(-1.0, [Math]::Min(1.0, $v))
        $bw.Write([int16]([Math]::Round($x * 31000)))
    }
    $bw.Flush(); $bw.Close(); $fs.Close()
}

# ---------------------------------------------------------------------------
# 归一化到目标峰值 + 首尾淡入淡出（不留爆音）
# ---------------------------------------------------------------------------
function Finish([double[]]$s, [double]$peak, [int]$fadeIn = 8, [int]$fadeOut = 900)
{
    $mx = 0.0
    foreach ($v in $s) { if ([Math]::Abs($v) -gt $mx) { $mx = [Math]::Abs($v) } }
    if ($mx -lt 1e-9) { return $s }
    $g = $peak / $mx
    $n = $s.Count
    for ($i = 0; $i -lt $n; $i++) {
        $s[$i] = $s[$i] * $g
        if ($i -lt $fadeIn) { $s[$i] = $s[$i] * ($i / $fadeIn) }
        $tail = $n - 1 - $i
        if ($tail -lt $fadeOut) { $s[$i] = $s[$i] * ($tail / $fadeOut) }
    }
    return $s
}

# ---------------------------------------------------------------------------
# 在一段弹跳录音里找「最响的一次撞击」，返回它前面的起音时刻（秒）
# 做法：3 ms 窗口算 RMS 包络 → 找局部极大 → 挑包络最高的那个
# ---------------------------------------------------------------------------
function Find-StrongestHit([double[]]$s)
{
    $win = 66                      # 3 ms
    $m = [int][Math]::Floor($s.Length / $win)
    $best = 0.0; $bestK = 0
    for ($k = 1; $k -lt $m - 1; $k++) {
        $e = 0.0
        for ($j = 0; $j -lt $win; $j++) { $e += $s[$k * $win + $j] * $s[$k * $win + $j] }
        $e = [Math]::Sqrt($e / $win)
        if ($e -gt $best -and $e -ge 0) {
            # 只要上升沿（前一个窗口更小、后一个窗口更大或相近）
            $prev = 0.0
            for ($j = 0; $j -lt $win; $j++) { $prev += $s[($k - 1) * $win + $j] * $s[($k - 1) * $win + $j] }
            $prev = [Math]::Sqrt($prev / $win)
            if ($e -gt $prev * 1.6) { $best = $e; $bestK = $k }
        }
    }
    return $bestK * $win / [double]$rate
}

# ---------------------------------------------------------------------------
# 找「第一次」达到 0.5 倍峰值的起音点（秒）
# 派生球拍声时必须用它：三个变体的滤镜不同，包络最高点会落在不同的弹跳上，
# 用「最响的那次」会导致三版切到不同撞击，音色对不上。
# ---------------------------------------------------------------------------
function Find-FirstHit([double[]]$s)
{
    $win = 66
    $m = [int][Math]::Floor($s.Length / $win)
    $mx = 0.0
    for ($k = 1; $k -lt $m - 1; $k++) {
        $e = 0.0
        for ($j = 0; $j -lt $win; $j++) { $e += $s[$k * $win + $j] * $s[$k * $win + $j] }
        $e = [Math]::Sqrt($e / $win)
        if ($e -gt $mx) { $mx = $e }
    }
    for ($k = 2; $k -lt $m - 1; $k++) {
        $e = 0.0
        for ($j = 0; $j -lt $win; $j++) { $e += $s[$k * $win + $j] * $s[$k * $win + $j] }
        $e = [Math]::Sqrt($e / $win)
        $prev = 0.0
        for ($j = 0; $j -lt $win; $j++) { $prev += $s[($k - 1) * $win + $j] * $s[($k - 1) * $win + $j] }
        $prev = [Math]::Sqrt($prev / $win)
        if ($e -gt 0.5 * $mx -and $e -gt $prev * 1.6) { return $k * $win / [double]$rate }
    }
    return 0.0
}

# ---------------------------------------------------------------------------
# 从「起音时刻」切一段出来
# 参数：startSec —— double，起音点；pre —— 前置留白秒数；dur —— 总时长秒数
# ---------------------------------------------------------------------------
function Cut([double[]]$s, [double]$startSec, [double]$pre, [double]$dur)
{
    $i0 = [int](($startSec - $pre) * $rate)
    if ($i0 -lt 0) { $i0 = 0 }
    $len = [int]($dur * $rate)
    if ($i0 + $len -gt $s.Length) { $len = $s.Length - $i0 }
    $o = New-Object double[] $len
    for ($i = 0; $i -lt $len; $i++) { $o[$i] = $s[$i0 + $i] }
    return $o
}

# ===========================================================================
# 1) 落桌：5 段真实录音各切一声
# ===========================================================================
$srcs = @(
    @{ File = "$rawDir\bsb_2236.mp3"; Name = '落桌_real_1' },
    @{ File = "$rawDir\bsb_2237.mp3"; Name = '落桌_real_2' },
    @{ File = "$rawDir\bsb_2238.mp3"; Name = '落桌_real_3' },
    @{ File = "$rawDir\bsb_2239.mp3"; Name = '落桌_real_4' },
    @{ File = "$rawDir\ofs_pingpong_bounce.mp3"; Name = '落桌_real_5' }
)

$cutMap = @{}
foreach ($s in $srcs) {
    if (-not (Test-Path $s.File)) { Write-Output "缺文件：$($s.File)"; continue }
    $pcm = Read-Pcm $s.File
    $t = Find-StrongestHit $pcm
    $one = Cut $pcm $t 0.006 0.24
    $one = Finish $one 0.85 10 800
    Write-Wav "$audit\$($s.Name).wav" $one
    $cutMap[$s.Name] = $t
    Write-Output ("{0}  源={1}  起音 {2:N3}s  切出 {3} 采样" -f $s.Name, (Split-Path $s.File -Leaf), $t, $one.Length)
}

# ===========================================================================
# 2) 击球：用落桌录音派生（低通 + 降调 = 胶皮把高频吃掉）
#    降调用 asetrate（同时变慢），再用 atempo 把时长拉回 ~0.18s，
#    最后由 lowpass 决定「闷」到什么程度。
# ===========================================================================
$hitBase = "$rawDir\bsb_2236.mp3"
$hitSpecs = @(
    @{ Name = '击球_real_A_闷';   Filter = 'asetrate=22050*0.58,aresample=22050,atempo=1.72,lowpass=f=1700,highpass=f=90' },
    @{ Name = '击球_real_B_中';   Filter = 'asetrate=22050*0.70,aresample=22050,atempo=1.43,lowpass=f=2600,highpass=f=90' },
    @{ Name = '击球_real_C_脆';   Filter = 'asetrate=22050*0.84,aresample=22050,atempo=1.19,lowpass=f=3800,highpass=f=90' }
)

if (Test-Path $hitBase) {
    # 注意：asetrate 会把整段的时间轴一起拉长/压短，所以不能用原始段落里算出来的
    # 起音时刻去切——那样会切到尾巴上（第一版就切成了「静音 + 尾部余振」）。
    # 正确做法是：先按滤镜把整段处理完，再在**处理后的信号**上重新找起音点。
    foreach ($h in $hitSpecs) {
        $pcm = Read-Pcm $hitBase $h.Filter
        $tOn = Find-FirstHit $pcm
        $one = Cut $pcm $tOn 0.005 0.20
        $one = Finish $one 0.85 10 700
        Write-Wav "$audit\$($h.Name).wav" $one
        Write-Output ("{0}  起音 {1:N3}s  {2} 采样" -f $h.Name, $tOn, $one.Length)
    }
}

# ===========================================================================
# 3) 游戏默认先用「落桌_real_2」和「击球_real_B_中」
#    （想换别的版本，改这两行重跑即可）
# ===========================================================================
Copy-Item "$audit\落桌_real_2.wav" "$sndDir\bounce.wav" -Force
Copy-Item "$audit\击球_real_B_中.wav" "$sndDir\hit.wav" -Force

Write-Output "----"
Write-Output "试听目录：$audit"
Write-Output "游戏音效：$sndDir"