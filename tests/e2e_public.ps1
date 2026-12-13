# 公网隧道端到端自检：中继 + cpolar 隧道 + 两个游戏进程（一个走本地、一个走公网地址）
# 这模拟的就是「你在深圳、对方在外地」的真实链路
$ErrorActionPreference = 'Stop'
$root   = "D:\Projects\AI\乒乓对决"
$rel    = "$root\build\Release"
$logDir = "$root\tests\out"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Get-CimInstance Win32_Process -Filter "Name='python.exe'" |
  Where-Object { $_.CommandLine -like '*relay_server.py*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
Get-Process cpolar -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne (Get-Service cpolar).PSBase  } | Out-Null

# 1. 中继
Start-Process python -ArgumentList "$root\服务器\relay_server.py" -WindowStyle Hidden `
    -RedirectStandardOutput "$logDir\relay_pub.log" -RedirectStandardError "$logDir\relay_pub_err.log"
Start-Sleep -Seconds 1
Write-Host "[1/4] 中继已起（45679）"

# 2. cpolar 隧道（必须带 -log=stdout 才会打印 Forwarding 地址）
$cpLog = "$logDir\cpolar_tunnel.log"
if (Test-Path $cpLog) { Remove-Item $cpLog -Force }
$cp = Start-Process "D:\Dev\Tools\Cpolar\cpolar.exe" -ArgumentList "tcp","45679","-log=stdout" `
    -RedirectStandardOutput $cpLog -RedirectStandardError "$logDir\cpolar_tunnel_err.log" -WindowStyle Hidden -PassThru

$pub = $null
for ($i = 0; $i -lt 40; $i++) {
    Start-Sleep -Milliseconds 500
    $txt = Get-Content $cpLog -Raw -ErrorAction SilentlyContinue
    if ($txt -match 'Tunnel established at tcp://([^\s"]+)') { $pub = $Matches[1]; break }
}
if (-not $pub) { Write-Host "[!] 没拿到公网地址"; Get-Content $cpLog | Select-Object -Last 6; exit 1 }
Write-Host "[2/4] cpolar 隧道已开：$pub"

# 3. 主机：走本地地址
$hostLog = "$logDir\host_pub.log"
$ph = Start-Process "$rel\PingPongDuel.exe" -ArgumentList "--srvhost","127.0.0.1:45679","--netbot","--netframes","1800","--shotname","h.bmp" `
    -WorkingDirectory $rel -RedirectStandardOutput $hostLog -RedirectStandardError "$logDir\host_pub_err.log" -PassThru
$code = $null
for ($i = 0; $i -lt 60; $i++) {
    Start-Sleep -Milliseconds 250
    $t = Get-Content $hostLog -Raw -ErrorAction SilentlyContinue
    if ($t -match '房间号\s+([0-9A-Z]{6})') { $code = $Matches[1]; break }
}
if (-not $code) { Write-Host "[!] 主机没建出房间"; exit 1 }
Write-Host "[3/4] 主机建房成功，房间号 $code"

# 4. 客机：走公网隧道地址（模拟异地）
$joinLog = "$logDir\join_pub.log"
$pj = Start-Process "$rel\PingPongDuel.exe" -ArgumentList "--srvjoin",$pub,$code,"--netbot","--netframes","1800","--shotname","j.bmp" `
    -WorkingDirectory $rel -RedirectStandardOutput $joinLog -RedirectStandardError "$logDir\join_pub_err.log" -PassThru

$ph.WaitForExit(90000) | Out-Null
$pj.WaitForExit(90000) | Out-Null
Start-Sleep -Milliseconds 500
Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Stop-Process -Id $cp.Id -Force -ErrorAction SilentlyContinue
Get-CimInstance Win32_Process -Filter "Name='python.exe'" |
  Where-Object { $_.CommandLine -like '*relay_server.py*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }

Write-Host "[4/4] 对局结束`n"
Write-Host "========= 客机日志（经公网隧道）========="
Get-Content $joinLog -Encoding utf8 | Select-Object -Last 10
Write-Host "`n========= 主机日志 ========="
Get-Content $hostLog -Encoding utf8 | Select-Object -Last 5