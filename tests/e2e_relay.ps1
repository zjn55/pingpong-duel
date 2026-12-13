# 端到端自检：本机起中继服务器 → 主机建房间 → 客机按房间号进 → 双方机器人对打 → 核对两边日志
# 用法：pwsh -NoProfile -File tests\e2e_relay.ps1
$ErrorActionPreference = 'Stop'
$root = "D:\Projects\AI\乒乓对决"
$rel  = "$root\build\Release"
$logDir = "$root\tests\out"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
# 清掉上次的中继进程（只杀命令行里带 relay_server.py 的 python）
Get-CimInstance Win32_Process -Filter "Name='python.exe'" |
  Where-Object { $_.CommandLine -like '*relay_server.py*' } |
  ForEach-Object { Stop-Process -Id $_.ProcessId -Force }

$srvLog = "$logDir\relay.log"
$srv = Start-Process python -ArgumentList "$root\服务器\relay_server.py" -WindowStyle Hidden `
        -RedirectStandardOutput $srvLog -RedirectStandardError "$logDir\relay_err.log" -PassThru
Start-Sleep -Seconds 1
Write-Host "[e2e] 中继已起 pid=$($srv.Id)"

$hostLog = "$logDir\host.log"
$joinLog = "$logDir\join.log"
$ph = Start-Process "$rel\PingPongDuel.exe" -ArgumentList "--srvhost","127.0.0.1:45679","--netbot","--netframes","2400","--shotname","host_shot.bmp" `
        -WorkingDirectory $rel -RedirectStandardOutput $hostLog -RedirectStandardError "$logDir\host_err.log" -PassThru

# 等房间号出现在主机日志里
$code = $null
for ($i = 0; $i -lt 60; $i++) {
  Start-Sleep -Milliseconds 250
  $txt = Get-Content $hostLog -Raw -ErrorAction SilentlyContinue
  if ($txt -match '房间号\s+([0-9A-Z]{6})') { $code = $Matches[1]; break }
}
if (-not $code) { Write-Host "[e2e] 失败：没等到房间号"; exit 1 }
Write-Host "[e2e] 房间号 = $code"

$pj = Start-Process "$rel\PingPongDuel.exe" -ArgumentList "--srvjoin","127.0.0.1:45679",$code,"--netbot","--netframes","2400","--shotname","join_shot.bmp" `
        -WorkingDirectory $rel -RedirectStandardOutput $joinLog -RedirectStandardError "$logDir\join_err.log" -PassThru

$ph.WaitForExit(60000) | Out-Null
$pj.WaitForExit(60000) | Out-Null
Start-Sleep -Milliseconds 500
Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue

Write-Host "`n=========== 主机日志 ==========="
Get-Content $hostLog -Encoding utf8 | Select-Object -Last 14
Write-Host "`n=========== 客机日志 ==========="
Get-Content $joinLog -Encoding utf8 | Select-Object -Last 14
Write-Host "`n=========== 中继日志 ==========="
Get-Content $srvLog -Encoding utf8 | Select-Object -Last 12