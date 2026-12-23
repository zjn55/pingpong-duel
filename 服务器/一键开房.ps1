# =============================================================================
# 乒乓对决 —— 一键开房
# 双击 服务器\一键开房.bat 之后，这个脚本会自动做完下面四件事：
#   1) 在本机启动中继服务器（TCP 45679）
#   2) 启动 cpolar 公网隧道，把 45679 暴露到公网
#   3) 从 cpolar 日志里抓出公网地址，写进游戏目录 server_addr.txt 并复制到剪贴板
#   4) 打开游戏并直接进入「服务器联机」页（地址自动读取，不用手填）
# 关掉这个窗口就等于关掉房间（中继和隧道会一起停）。
# =============================================================================

param(
    [switch]$NoGame,   # 只搭房间，不自动开游戏
    [switch]$Test      # 自检用：不启动游戏、不等人按键，拿到地址就收尾
)

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path          # ...\服务器
$root = Split-Path -Parent $here                                 # 项目根（打包后就是 乒乓对决\）
$port = 45679

function Say([string]$text, [string]$color = 'Gray') { Write-Host $text -ForegroundColor $color }
function Title([string]$text) { $Host.UI.RawUI.WindowTitle = $text }

Title '乒乓对决 · 一键开房（开着别关）'
Say ''
Say '  ╔══════════════════════════════════════════════════════╗' 'Cyan'
Say '  ║            乒 乓 对 决  ——  一 键 开 房              ║' 'Cyan'
Say '  ╚══════════════════════════════════════════════════════╝' 'Cyan'
Say ''

# ---------- 1. 找 Python ----------
$py = $null
$pyPre = @()
foreach ($cand in @('python', 'py')) {
    $cmd = Get-Command $cand -ErrorAction SilentlyContinue
    if ($cmd) {
        $py = $cmd.Source
        if ($cand -eq 'py') { $pyPre = @('-3') }
        break
    }
}
if (-not $py) {
    Say '  [×] 没找到 Python。' 'Red'
    Say '      中继服务器需要 Python 3，装好后重新双击这个 bat。' 'Yellow'
    Say '      下载：https://www.python.org/downloads/  （安装时勾选 Add to PATH）' 'Gray'
    Read-Host '  按回车退出'
    exit 1
}
Say "  [√] Python：$py" 'DarkGray'

# ---------- 2. 启动中继 ----------
$inUse = $null
try { $inUse = Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue } catch { }
if ($inUse) {
    Say "  [!] 端口 $port 已经在监听，说明中继已经在跑，不再重复启动。" 'Yellow'
    $relay = $null
} else {
    $relayOut = Join-Path $env:TEMP 'pp_relay_out.log'
    $relayErr = Join-Path $env:TEMP 'pp_relay_err.log'
    Remove-Item $relayOut, $relayErr -ErrorAction SilentlyContinue
    $relay = Start-Process -FilePath $py -ArgumentList ($pyPre + @('relay_server.py', "$port")) `
        -WorkingDirectory $here -RedirectStandardOutput $relayOut -RedirectStandardError $relayErr `
        -WindowStyle Hidden -PassThru
    Start-Sleep -Milliseconds 1200
    if ($relay.HasExited) {
        Say '  [×] 中继服务器启动失败，日志如下：' 'Red'
        Get-Content $relayErr -ErrorAction SilentlyContinue | ForEach-Object { Say "      $_" 'DarkGray' }
        Read-Host '  按回车退出'
        exit 1
    }
    Say "  [√] 中继服务器已启动（TCP $port，进程 $($relay.Id)）" 'Green'
}

# ---------- 3. 启动 cpolar 隧道 ----------
$cpolar = (Get-Command cpolar -ErrorAction SilentlyContinue).Source
if (-not $cpolar) {
    # PATH 里没有就按常见安装位置找一遍（不写死任何一台机器的路径，换人换机器都能用）
    foreach ($p in @("$env:LOCALAPPDATA\cpolar\cpolar.exe",
                     "$env:ProgramFiles\cpolar\cpolar.exe",
                     "${env:ProgramFiles(x86)}\cpolar\cpolar.exe",
                     "$env:USERPROFILE\cpolar\cpolar.exe")) {
        if (Test-Path $p) { $cpolar = $p; break }
    }
}
if (-not $cpolar) {
    Say '  [×] 没找到 cpolar，公网隧道打不开。' 'Red'
    Say '      装一次即可：https://www.cpolar.com/ ，装完 cpolar status 能跑就行。' 'Yellow'
    Say '      （只开局域网局打的话可以忽略：本机 IP + 端口 45679 一样能连）' 'DarkGray'
    Read-Host '  按回车退出'
    exit 1
}
Say "  [√] cpolar：$cpolar" 'DarkGray'

$cpOut = Join-Path $env:TEMP 'pp_cpolar_out.log'
$cpErr = Join-Path $env:TEMP 'pp_cpolar_err.log'
Remove-Item $cpOut, $cpErr -ErrorAction SilentlyContinue
# -log=stdout 是关键：不加这个参数 cpolar 不打印公网地址
$cp = Start-Process -FilePath $cpolar -ArgumentList @('tcp', "$port", '-log=stdout') `
    -RedirectStandardOutput $cpOut -RedirectStandardError $cpErr -WindowStyle Hidden -PassThru

Say '  [·] 正在等 cpolar 分配公网地址...' 'DarkGray'
$addr = $null
for ($i = 0; $i -lt 60; $i++) {
    Start-Sleep -Milliseconds 500
    if ($cp.HasExited) { break }
    foreach ($f in @($cpOut, $cpErr)) {
        if (Test-Path $f) {
            $txt = Get-Content $f -Raw -ErrorAction SilentlyContinue
            if ($txt -and $txt -match 'Tunnel established at\s+tcp://([^\s",]+)') { $addr = $Matches[1]; break }
        }
    }
    if ($addr) { break }
}

if (-not $addr) {
    Say ''
    Say '  [×] 没能拿到公网地址。可能原因：' 'Red'
    Say '      · cpolar 还没登录：先在 cmd 里跑一次 cpolar authtoken <你的token>' 'Yellow'
    Say '      · 免费账号的隧道数量已满：去 cpolar 后台把旧隧道关掉' 'Yellow'
    Say '      · 网络被拦：换个网络或稍后再试' 'Yellow'
    foreach ($f in @($cpOut, $cpErr)) {
        if (Test-Path $f) { Say "      --- $f ---" 'DarkGray'; Get-Content $f -Tail 12 | ForEach-Object { Say "      $_" 'DarkGray' } }
    }
    Say ''
    Say '  仍然可以局域网联机：把你本机 IP 加 :45679 填进游戏即可。' 'DarkGray'
    Read-Host '  按回车退出'
    if ($cp -and -not $cp.HasExited) { Stop-Process -Id $cp.Id -Force -ErrorAction SilentlyContinue }
    if ($relay -and -not $relay.HasExited) { Stop-Process -Id $relay.Id -Force -ErrorAction SilentlyContinue }
    exit 1
}

# ---------- 4. 找游戏、写地址文件 ----------
$exe = $null
foreach ($p in @((Join-Path $root 'PingPongDuel.exe'),
                 (Join-Path $root '可执行文件\PingPongDuel.exe'),
                 (Join-Path $root 'build\Release\PingPongDuel.exe'))) {
    if (Test-Path $p) { $exe = $p; break }
}
$gameDir = if ($exe) { Split-Path -Parent $exe } else { $root }
$addrFile = Join-Path $gameDir 'server_addr.txt'
try {
    [System.IO.File]::WriteAllText($addrFile, $addr, (New-Object System.Text.UTF8Encoding($false)))
    Say "  [√] 地址已写入 $addrFile（游戏会自动读取，不用手填）" 'Green'
} catch {
    Say "  [!] 写入地址文件失败：$($_.Exception.Message)" 'Yellow'
}

# ---------- 5. 汇报地址 ----------
Set-Clipboard -Value $addr -ErrorAction SilentlyContinue
Say ''
Say '  ════════════════════════════════════════════════════════' 'Green'
Say '        公 网 服 务 器 地 址 （已复制到剪贴板）' 'Green'
Say ''
Say "              $addr" 'Yellow'
Say ''
Say '  ════════════════════════════════════════════════════════' 'Green'
Say ''
Say '  接下来这样做：' 'White'
Say '    1. 游戏会自动打开「服务器联机」页，地址已经读好了，直接点「创建房间」' 'White'
Say '    2. 屏幕上会出现一个 6 位房间号，把上面的地址和房间号一起发给对方' 'White'
Say '    3. 对方复制这段文字到剪贴板，打开游戏点「服务器联机」，地址会自动填好；' 'White'
Say '       再填入 6 位房间号，点「进入房间」' 'White'
Say ''
Say '  注意：地址里冒号后面的端口每次开房都会变，必须发最新的那个。' 'DarkGray'
Say '        这个窗口别关，关了房间就没了。' 'DarkGray'
Say ''

# ---------- 6. 打开游戏 ----------
if (-not $exe) {
    Say '  [!] 没找到 PingPongDuel.exe，请自己双击游戏。' 'Yellow'
    $game = $null
} elseif ($NoGame -or $Test) {
    Say "  [·] 跳过自动开游戏（$exe）" 'DarkGray'
    $game = $null
} else {
    Say "  [·] 正在打开游戏：$exe" 'DarkGray'
    $game = Start-Process -FilePath $exe -ArgumentList '--srvpage' -WorkingDirectory $gameDir -PassThru
}

Say ''
if (-not $Test) {
    Say '  按任意键结束房间（会关掉中继和隧道）。' 'DarkGray'
    $null = $Host.UI.RawUI.ReadKey('NoEcho,IncludeKeyDown')
} else {
    Say '  [测试模式] 8 秒后自动收尾。' 'DarkGray'
    Start-Sleep -Seconds 8
}

# ---------- 7. 收尾 ----------
Say ''
Say '  正在关闭...' 'DarkGray'
if ($cp   -and -not $cp.HasExited)   { Stop-Process -Id $cp.Id -Force -ErrorAction SilentlyContinue }
if ($relay -and -not $relay.HasExited) { Stop-Process -Id $relay.Id -Force -ErrorAction SilentlyContinue }
# 房间关了就把这次的地址文件清掉，免得下次打开游戏还读到一个已经失效的旧地址
if ($addrFile -and (Test-Path $addrFile)) {
    try {
        if ((Get-Content $addrFile -Raw -ErrorAction SilentlyContinue).Trim() -eq $addr) {
            Remove-Item $addrFile -Force -ErrorAction SilentlyContinue
        }
    } catch { }
}
if ($game -and -not $game.HasExited) { }   # 游戏不替你关，自己决定
Say '  房间已关闭。' 'Gray'
Start-Sleep -Milliseconds 600