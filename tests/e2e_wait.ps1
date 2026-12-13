# 专测「房主建好房、对面姗姗来迟」：房主先等 20 秒，客机再进。
# 这是为了验证「等对面敲房间号」不会被 6 秒超时误判成断线（修复前必挂）。
# 用法：pwsh -NoProfile -File tests\e2e_wait.ps1
$ErrorActionPreference = 'Stop'
$root = "D:\Projects\AI\乒乓对决"
$rel  = "$root\build\Release"
$logDir = "$root\tests\out"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Get-CimInstance Win32_Process -Filter "Name='python.exe'" |
  Where-Object { $_.CommandLine -like '*relay_server.py*' } |
  ForEach-Object { Stop-Process -Id $_.ProcessId -Force }

$srvLog = "$logDir\relay_wait.log"
$srv = Start-Process python -ArgumentList "$root\服务器\relay_server.py" -WindowStyle Hidden `
        -RedirectStandardOutput $srvLog -RedirectStandardError "$logDir\relay_wait_err.log" -PassThru
Start-Sleep -Seconds 1
Write-Host "[wait] 中继已起 pid=$($srv.Id)"

$hostLog = "$logDir\host_wait.log"
$joinLog = "$logDir\join_wait.log"
$ph = Start-Process "$rel\PingPongDuel.exe" -ArgumentList "--srvhost","127.0.0.1:45679","--netbot","--netframes","2400","--shotname","host_wait.bmp" `
        -WorkingDirectory $rel -RedirectStandardOutput $hostLog -RedirectStandardError "$logDir\host_wait_err.log" -PassThru

$code = $null
for ($i = 0; $i -lt 60; $i++) {
  Start-Sleep -Milliseconds 250
  $txt = Get-Content $hostLog -Raw -ErrorAction SilentlyContinue
  if ($txt -match '房间号\s+([0-9A-Z]{6})') { $code = $Matches[1]; break }
}
if (-not $code) { Write-Host "[wait] 失败：没等到房间号"; exit 1 }
Write-Host "[wait] 房间号 = $code，先干等 20 秒（旧版第 6 秒就断）..."

Start-Sleep -Seconds 20

if ($ph.HasExited) {
  Write-Host "[wait] ✗ 房主进程已经退了，说明等待期间被判成断线"
  Get-Content $hostLog -Encoding utf8 | Select-Object -Last 8
  Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue
  exit 1
}
Write-Host "[wait] ✓ 20 秒后房主还活着，客机现在进房"

$pj = Start-Process "$rel\PingPongDuel.exe" -ArgumentList "--srvjoin","127.0.0.1:45679",$code,"--netbot","--netframes","2400","--shotname","join_wait.bmp" `
        -WorkingDirectory $rel -RedirectStandardOutput $joinLog -RedirectStandardError "$logDir\join_wait_err.log" -PassThru

$ph.WaitForExit(90000) | Out-Null
$pj.WaitForExit(90000) | Out-Null
Start-Sleep -Milliseconds 500
Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue

Write-Host "`n=========== 主机日志 ==========="
Get-Content $hostLog -Encoding utf8 | Select-Object -Last 16
Write-Host "`n=========== 客机日志 ==========="
Get-Content $joinLog -Encoding utf8 | Select-Object -Last 16
Write-Host "`n=========== 中继日志 ==========="
Get-Content $srvLog -Encoding utf8 | Select-Object -Last 12