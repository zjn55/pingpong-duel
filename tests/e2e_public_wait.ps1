# 公网版「慢加入」验证：中继 + cpolar 隧道 → 房主连公网地址 → 等 25 秒 → 客机进房
# 用来确认「房主干等对面敲房间号」在真实隧道上也不会被误判断线（cpolar 空闲会掐连接）。
# 用法：pwsh -NoProfile -File tests\e2e_public_wait.ps1
$ErrorActionPreference = 'Stop'
$root = "D:\Projects\AI\乒乓对决"
$rel  = "$root\build\Release"
$logDir = "$root\tests\out"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Get-CimInstance Win32_Process -Filter "Name='python.exe'" |
  Where-Object { $_.CommandLine -like '*relay_server.py*' } |
  ForEach-Object { Stop-Process -Id $_.ProcessId -Force }

# 1) 中继
$srvLog = "$logDir\pt_relay.log"
$srv = Start-Process python -ArgumentList "$root\服务器\relay_server.py" -WindowStyle Hidden `
        -RedirectStandardOutput $srvLog -RedirectStandardError "$logDir\pt_relay_err.log" -PassThru
Start-Sleep -Seconds 1
Write-Host "[pub] 中继 pid=$($srv.Id)"

# 2) cpolar 隧道
$cpolar = "D:\Dev\Tools\Cpolar\cpolar.exe"
if (-not (Test-Path $cpolar)) { $cpolar = (Get-Command cpolar).Source }
$cpOut = "$logDir\pt_cpolar.log"
$cp = Start-Process $cpolar -ArgumentList @('tcp', '45679', '-log=stdout') `
        -RedirectStandardOutput $cpOut -RedirectStandardError "$logDir\pt_cpolar_err.log" -WindowStyle Hidden -PassThru

$addr = $null
for ($i = 0; $i -lt 60; $i++) {
  Start-Sleep -Milliseconds 500
  $txt = Get-Content $cpOut -Raw -ErrorAction SilentlyContinue
  if ($txt -and $txt -match 'Tunnel established at\s+tcp://([^\s",]+)') { $addr = $Matches[1]; break }
}
if (-not $addr) { Write-Host "[pub] 失败：隧道没起来"; Get-Content $cpOut -Tail 10; exit 1 }
Write-Host "[pub] 公网地址 = $addr"

# 3) 房主连公网地址（和用户实际操作一样，不是 127.0.0.1）
$hostLog = "$logDir\pt_host.log"
$joinLog = "$logDir\pt_join.log"
$ph = Start-Process "$rel\PingPongDuel.exe" -ArgumentList "--srvhost",$addr,"--netbot","--netframes","800","--shotname","pt_host.bmp" `
        -WorkingDirectory $rel -RedirectStandardOutput $hostLog -RedirectStandardError "$logDir\pt_host_err.log" -PassThru

$code = $null
for ($i = 0; $i -lt 120; $i++) {
  Start-Sleep -Milliseconds 250
  $txt = Get-Content $hostLog -Raw -ErrorAction SilentlyContinue
  if ($txt -match '房间号\s+([0-9A-Z]{6})') { $code = $Matches[1]; break }
}
if (-not $code) {
  Write-Host "[pub] 失败：房主通过公网建房间没成功"
  Get-Content $hostLog -Encoding utf8 | Select-Object -Last 6
  Stop-Process -Id $cp.Id, $srv.Id -Force -ErrorAction SilentlyContinue
  exit 1
}
Write-Host "[pub] 房间号 = $code ，干等 25 秒（隧道空闲最容易在这里被掐）..."
Start-Sleep -Seconds 25

if ($ph.HasExited) {
  Write-Host "[pub] ✗ 房主已退出：等待期间被误判断线"
  Get-Content $hostLog -Encoding utf8 | Select-Object -Last 8
  Stop-Process -Id $cp.Id, $srv.Id -Force -ErrorAction SilentlyContinue
  exit 1
}
Write-Host "[pub] ✓ 25 秒后房主仍在线，客机从公网进房"

$pj = Start-Process "$rel\PingPongDuel.exe" -ArgumentList "--srvjoin",$addr,$code,"--netbot","--netframes","800","--shotname","pt_join.bmp" `
        -WorkingDirectory $rel -RedirectStandardOutput $joinLog -RedirectStandardError "$logDir\pt_join_err.log" -PassThru

$ph.WaitForExit(120000) | Out-Null
$pj.WaitForExit(120000) | Out-Null
Start-Sleep -Milliseconds 500
Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Stop-Process -Id $cp.Id, $srv.Id -Force -ErrorAction SilentlyContinue

Write-Host "`n=========== 主机日志（公网）==========="
Get-Content $hostLog -Encoding utf8 | Select-Object -Last 10
Write-Host "`n=========== 客机日志（公网）==========="
Get-Content $joinLog -Encoding utf8 | Select-Object -Last 10
Write-Host "`n[pub] ✓ 隧道已关闭"