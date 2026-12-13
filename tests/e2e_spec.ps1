# 观战视角自检：房主 + 1 个对手在场上打，第 3 人坐椅子观战（相机绕球桌环绕）
# 用法：pwsh -NoProfile -File tests\e2e_spec.ps1
$ErrorActionPreference = 'Stop'
$root = "D:\Projects\AI\乒乓对决"
$rel  = "$root\build\Release"
$logDir = "$root\tests\out"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Get-CimInstance Win32_Process -Filter "Name='python.exe'" |
  Where-Object { $_.CommandLine -like '*relay_server.py*' } |
  ForEach-Object { Stop-Process -Id $_.ProcessId -Force }

$srv = Start-Process python -ArgumentList "$root\服务器\relay_server.py" -WindowStyle Hidden `
        -RedirectStandardOutput "$logDir\relay_spec.log" -RedirectStandardError "$logDir\relay_spec_err.log" -PassThru
Start-Sleep -Seconds 1

$hostLog = "$logDir\host_spec.log"
$ph = Start-Process "$rel\PingPongDuel.exe" `
        -ArgumentList "--srvhost","127.0.0.1:45679","--netbot","--netneed","3","--bo","1","--netframes","2600" `
        -WorkingDirectory $rel -RedirectStandardOutput $hostLog -RedirectStandardError "$logDir\host_spec_err.log" -PassThru

$code = $null
for ($i = 0; $i -lt 60; $i++) {
  Start-Sleep -Milliseconds 250
  $t = Get-Content $hostLog -Raw -ErrorAction SilentlyContinue
  if ($t -match '房间号\s+([0-9A-Z]{6})') { $code = $Matches[1]; break }
}
if (-not $code) { Write-Host "[e2e] 没等到房间号"; exit 1 }
Write-Host "[e2e] 房间号 = $code"

$p1 = Start-Process "$rel\PingPongDuel.exe" `
        -ArgumentList "--srvjoin","127.0.0.1:45679",$code,"--netbot","--netframes","2600" `
        -WorkingDirectory $rel -RedirectStandardOutput "$logDir\join_spec1.log" -RedirectStandardError "$logDir\join_spec1_err.log" -PassThru
Start-Sleep -Milliseconds 700

$p2 = Start-Process "$rel\PingPongDuel.exe" `
        -ArgumentList "--srvjoin","127.0.0.1:45679",$code,"--netbot","--netframes","700","--shotname","spec_shot.bmp" `
        -WorkingDirectory $rel -RedirectStandardOutput "$logDir\join_spec2.log" -RedirectStandardError "$logDir\join_spec2_err.log" -PassThru

$p2.WaitForExit(60000) | Out-Null
$ph.WaitForExit(90000) | Out-Null
$p1.WaitForExit(90000) | Out-Null
Start-Sleep -Milliseconds 400
Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue

Write-Host "`n=== 观战者（3 号位）日志 ==="
Get-Content "$logDir\join_spec2.log" -Encoding utf8 | Select-String -Pattern '座位|观战|椅子|开局|快照' | Select-Object -Last 8
Write-Host "`n=== 房主日志 ==="
Get-Content $hostLog -Encoding utf8 | Select-String -Pattern '座位|开局|轮换|守擂' | Select-Object -Last 6