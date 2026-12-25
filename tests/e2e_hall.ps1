# 联机大厅端到端自测（当前统一球馆大厅流程）
# 用法：pwsh -File tests\e2e_hall.ps1 [-Which lan|remote|all] [-OutDir 目录] [-Port 45679]
#   lan    : 局域网大厅 —— 主机 --lan-enter 广播，客机 --lan-direct 127.0.0.1 单播直连
#   remote : 远程大厅   —— 脚本自起本地 relay_server.py（端口由 -Port 指定，默认 45679），主机 --srvhost，客机 --srvjoin 房间号
# 依赖：已编译的 build\Release\PingPongDuel.exe、Python 3（仅 remote 需要）
# 说明：对局过程由游戏内 LT 脚本（环境变量 LT_ROLE/LT_EXIT/LT_TARGET_NO/LT_TABLE/LT_NICK/LT_RETURN_ROUND）驱动，
#       脚本跑完经典 BO3 后回大厅再开一局道具 BO5，双方退出码 0 即通过。

param(
    [ValidateSet('lan', 'remote', 'all')]
    [string]$Which = 'all',
    [string]$OutDir = (Join-Path $env:TEMP 'ppd_e2e_hall'),
    [int]$Port = 45679
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root 'build\Release\PingPongDuel.exe'
$relay = Join-Path $root '服务器\relay_server.py'
$work = Split-Path $exe
$port = "$Port"

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if (-not (Test-Path $exe)) { throw "找不到游戏可执行文件：$exe（请先编译）" }

function Start-Game([string]$name, [string[]]$gargs, [hashtable]$envs = @{}) {
    $o = Join-Path $OutDir "$name.out.log"
    $e = Join-Path $OutDir "$name.err.log"
    foreach ($k in @('LT_ROLE', 'LT_TARGET_NO', 'LT_TABLE', 'LT_EXIT', 'LT_NICK', 'LT_PUBLIC', 'LT_RETURN_ROUND')) {
        Remove-Item "Env:$k" -ErrorAction SilentlyContinue
    }
    foreach ($k in $envs.Keys) { Set-Item -Path "Env:$k" -Value $envs[$k] }
    $p = Start-Process -FilePath $exe -ArgumentList $gargs -WorkingDirectory $work `
        -RedirectStandardOutput $o -RedirectStandardError $e -PassThru
    foreach ($k in $envs.Keys) { Remove-Item "Env:$k" -ErrorAction SilentlyContinue }
    return $p
}

function Wait-Game($p, [string]$name, [int]$timeoutMs) {
    $ok = $p.WaitForExit($timeoutMs)
    if (-not $ok) {
        try { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue } catch {}
        return 'TIMEOUT'
    }
    return $p.ExitCode
}

function Wait-Code([string]$name, [int]$tries = 80) {
    $f = Join-Path $OutDir "$name.out.log"
    for ($i = 0; $i -lt $tries; $i++) {
        Start-Sleep -Milliseconds 250
        $t = Get-Content $f -Raw -Encoding UTF8 -ErrorAction SilentlyContinue
        if ($t -and $t -match '房间号\s+([0-9A-Z]{6})') { return $Matches[1] }
    }
    return $null
}

$results = @()

if ($Which -eq 'lan' -or $Which -eq 'all') {
    # 局域网大厅：房主广播等，客人单播直连 127.0.0.1
    $ph = Start-Game 'lt_lan_host' @('--lan-enter', '--netbot', '--frames', '99999') `
        @{ LT_ROLE = 'host'; LT_TARGET_NO = '0'; LT_TABLE = '2'; LT_EXIT = '45'; LT_NICK = 'Host1'; LT_RETURN_ROUND = '1' }
    Start-Sleep -Milliseconds 1500
    $pg = Start-Game 'lt_lan_guest' @('--lan-direct', '127.0.0.1', '--netbot', '--frames', '99999') `
        @{ LT_ROLE = 'guest'; LT_EXIT = '43'; LT_NICK = 'Guest1' }
    $c1 = Wait-Game $ph 'lt_lan_host' 90000
    $c2 = Wait-Game $pg 'lt_lan_guest' 90000
    $results += [pscustomobject]@{ Scene = '局域网大厅'; Detail = '经典BO3 + 道具BO5'; Host = $c1; Guest = $c2 }
}

if ($Which -eq 'remote' -or $Which -eq 'all') {
    $srvOut = Join-Path $OutDir 'relay.out.log'
    $srvErr = Join-Path $OutDir 'relay.err.log'
    $srv = Start-Process -FilePath 'python' -ArgumentList $relay, $port -WindowStyle Hidden `
        -RedirectStandardOutput $srvOut -RedirectStandardError $srvErr -PassThru
    Start-Sleep -Milliseconds 1200
    try {
        if ($srv.HasExited) { throw "relay_server.py 没能启动（端口 $port 被占用？）" }
        $ph = Start-Game 'lt_rem_host' @('--srvhost', "127.0.0.1:$port", '--netbot', '--frames', '99999') `
            @{ LT_ROLE = 'host'; LT_TARGET_NO = '0'; LT_TABLE = '2'; LT_EXIT = '45'; LT_NICK = 'Host1'; LT_RETURN_ROUND = '1' }
        $code = Wait-Code 'lt_rem_host'
        if (-not $code) {
            Stop-Process -Id $ph.Id -Force -ErrorAction SilentlyContinue
            $results += [pscustomobject]@{ Scene = '远程大厅'; Detail = 'FAIL(未拿到房间号)'; Host = 'FAIL'; Guest = '-' }
        }
        else {
            $pg = Start-Game 'lt_rem_guest' @('--srvjoin', "127.0.0.1:$port", $code, '--netbot', '--frames', '99999') `
                @{ LT_ROLE = 'guest'; LT_EXIT = '43'; LT_NICK = 'Guest1' }
            $c1 = Wait-Game $ph 'lt_rem_host' 90000
            $c2 = Wait-Game $pg 'lt_rem_guest' 90000
            $results += [pscustomobject]@{ Scene = '远程大厅'; Detail = "房间号 $code，经典BO3 + 道具BO5"; Host = $c1; Guest = $c2 }
        }
    }
    finally {
        if ($srv -and -not $srv.HasExited) { Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue }
    }
}

$results | Format-Table -AutoSize | Out-String -Width 140 | Write-Host
$failed = $results | Where-Object { $_.Host -ne 0 -or ($_.Guest -ne 0 -and $_.Guest -ne '-') }
if ($failed) { Write-Host '存在失败项'; exit 1 }
Write-Host '全部通过'
exit 0