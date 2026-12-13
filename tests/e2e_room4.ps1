# 4 人房端到端自检：本机起中继 → 房主建房（BO1，等 4 人）→ 3 个客机按房间号进房
# → 自动开局 → 打完一场自动轮换（赢家守擂、输家下场、排队顶替）→ 核对四边日志
# 用法：pwsh -NoProfile -File tests\e2e_room4.ps1
$ErrorActionPreference = 'Stop'
$root = "D:\Projects\AI\乒乓对决"
$rel  = "$root\build\Release"
$logDir = "$root\tests\out"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Get-CimInstance Win32_Process -Filter "Name='python.exe'" |
  Where-Object { $_.CommandLine -like '*relay_server.py*' } |
  ForEach-Object { Stop-Process -Id $_.ProcessId -Force }

$srvLog = "$logDir\relay4.log"
$srv = Start-Process python -ArgumentList "$root\服务器\relay_server.py" -WindowStyle Hidden `
        -RedirectStandardOutput $srvLog -RedirectStandardError "$logDir\relay4_err.log" -PassThru
Start-Sleep -Seconds 1
Write-Host "[e2e4] 中继已起 pid=$($srv.Id)"

$hostLog = "$logDir\host4.log"
$ph = Start-Process "$rel\PingPongDuel.exe" `
        -ArgumentList "--srvhost","127.0.0.1:45679","--netbot","--netneed","4","--bo","1","--netframes","9000","--shotname","host4_shot.bmp" `
        -WorkingDirectory $rel -RedirectStandardOutput $hostLog -RedirectStandardError "$logDir\host4_err.log" -PassThru

$code = $null
for ($i = 0; $i -lt 60; $i++) {
  Start-Sleep -Milliseconds 250
  $txt = Get-Content $hostLog -Raw -ErrorAction SilentlyContinue
  if ($txt -match '房间号\s+([0-9A-Z]{6})') { $code = $Matches[1]; break }
}
if (-not $code) { Write-Host "[e2e4] 失败：没等到房间号"; exit 1 }
Write-Host "[e2e4] 房间号 = $code"

$jobs = @()
for ($k = 1; $k -le 3; $k++) {
  $jl = "$logDir\join4_$k.log"
  $jobs += Start-Process "$rel\PingPongDuel.exe" `
        -ArgumentList "--srvjoin","127.0.0.1:45679",$code,"--netbot","--netframes","9000","--shotname","join4_$k.bmp" `
        -WorkingDirectory $rel -RedirectStandardOutput $jl -RedirectStandardError "$logDir\join4_${k}_err.log" -PassThru
  Start-Sleep -Milliseconds 600
}

$ph.WaitForExit(240000) | Out-Null
foreach ($j in $jobs) { $j.WaitForExit(240000) | Out-Null }
Start-Sleep -Milliseconds 500
Get-Process PingPongDuel -ErrorAction SilentlyContinue | Stop-Process -Force
Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue

function Show-Log($path, $title, $n) {
  Write-Host "`n=========== $title ==========="
  if (Test-Path $path) { Get-Content $path -Encoding utf8 | Select-String -Pattern '联机|座位|轮换|守擂|结束' | Select-Object -Last $n }
}

Show-Log $hostLog "房主" 20
for ($k = 1; $k -le 3; $k++) { Show-Log "$logDir\join4_$k.log" "客机 $k" 14 }
Write-Host "`n=========== 中继 ==========="
Get-Content $srvLog -Encoding utf8 | Select-String -Pattern '建房间|进房间|离开|解散|满' | Select-Object -Last 14
