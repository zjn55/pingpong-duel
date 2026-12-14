# 生成道具使用音效：两声上行的「叮—叮」，带衰减和一点泛音，和击球/得分音区分得开
param([string]$Out = "D:\Projects\AI\乒乓对决\源代码\assets\sounds\item.wav")

$sr = 22050
$dur = 0.62
$n = [int]($sr * $dur)
$buf = New-Object 'double[]' $n

# 两段：0 ~ 0.30s 660Hz，0.24 ~ 0.62s 990Hz（后一声盖住前一声的尾巴）
function Add-Tone($buf, $sr, $startSec, $lenSec, $freq, $amp) {
    $s = [int]($startSec * $sr)
    $len = [int]($lenSec * $sr)
    for ($i = 0; $i -lt $len; $i++) {
        $idx = $s + $i
        if ($idx -ge $buf.Length) { break }
        $t = $i / $sr
        # 快速起音 + 指数衰减
        $atk = [Math]::Min(1.0, $i / ($sr * 0.008))
        $env = $atk * [Math]::Exp(-3.2 * $t)
        # 主音 + 一点二次泛音，听起来更「亮」
        $v = [Math]::Sin(2 * [Math]::PI * $freq * $t) + 0.28 * [Math]::Sin(2 * [Math]::PI * $freq * 2 * $t)
        $buf[$idx] += $amp * $env * $v
    }
}

Add-Tone $buf $sr 0.00 0.30 660.0 0.55
Add-Tone $buf $sr 0.24 0.38 990.0 0.50

# 归一化 + 写 16bit 单声道 wav
$max = 0.0
foreach ($v in $buf) { $a = [Math]::Abs($v); if ($a -gt $max) { $max = $a } }
$k = if ($max -gt 0) { 0.85 / $max } else { 1.0 }

$data = New-Object 'byte[]' ($buf.Length * 2)
for ($i = 0; $i -lt $buf.Length; $i++) {
    $s = [int]($buf[$i] * $k * 32767.0)
    if ($s -gt 32767) { $s = 32767 }
    if ($s -lt -32768) { $s = -32768 }
    $b = [BitConverter]::GetBytes([int16]$s)
    $data[$i * 2] = $b[0]
    $data[$i * 2 + 1] = $b[1]
}

$ms = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter($ms)
$bw.Write([System.Text.Encoding]::ASCII.GetBytes("RIFF"))
$bw.Write([int](36 + $data.Length))
$bw.Write([System.Text.Encoding]::ASCII.GetBytes("WAVE"))
$bw.Write([System.Text.Encoding]::ASCII.GetBytes("fmt "))
$bw.Write([int]16)
$bw.Write([int16]1)          # PCM
$bw.Write([int16]1)          # 单声道
$bw.Write([int]$sr)
$bw.Write([int]($sr * 2))    # byte rate
$bw.Write([int16]2)          # block align
$bw.Write([int16]16)         # bits
$bw.Write([System.Text.Encoding]::ASCII.GetBytes("data"))
$bw.Write([int]$data.Length)
$bw.Write($data)
$bw.Flush()
[System.IO.File]::WriteAllBytes($Out, $ms.ToArray())
$bw.Dispose()
$ms.Dispose()
"ok -> $Out  $((Get-Item $Out).Length) bytes"