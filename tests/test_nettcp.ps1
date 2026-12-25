# 编译并运行 NetTcp 自测（不动游戏的 CMake 工程，单独 cl.exe 编一次）
# 用法：pwsh -File tests\test_nettcp.ps1 [-Port 45679]
# 依赖：已装 VS（vcvars64.bat，可用环境变量 VCVARS64 指定）；中继服务器由脚本自己拉起，跑完自动关

param(
    [int]$Port = 45679
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot      # 项目根
$net  = Join-Path $root "源代码\src\net"
$out  = Join-Path $root "tests\out"
New-Item -ItemType Directory -Force -Path $out | Out-Null

# 找 vcvars64.bat：优先环境变量 VCVARS64 → vswhere 定位安装目录 → Visual Studio 常见路径 → 兜底递归搜索
$vcvars = $env:VCVARS64
if (-not $vcvars -or -not (Test-Path $vcvars)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $inst = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
        if ($inst) {
            $cand = Join-Path $inst.Trim() 'VC\Auxiliary\Build\vcvars64.bat'
            if (Test-Path $cand) { $vcvars = $cand }
        }
    }
}
if (-not $vcvars -or -not (Test-Path $vcvars)) {
    $roots = @(
        "C:\Program Files\Microsoft Visual Studio",
        "C:\Program Files (x86)\Microsoft Visual Studio",
        "D:\Dev\IDE"
    )
    foreach ($r in $roots) {
        if (-not (Test-Path $r)) { continue }
        $f = Get-ChildItem $r -Recurse -Filter vcvars64.bat -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($f) { $vcvars = $f.FullName; break }
    }
}
if (-not $vcvars -or -not (Test-Path $vcvars)) { throw "找不到 vcvars64.bat，请确认已安装 Visual Studio C++ 工具集（或用环境变量 VCVARS64 指定路径）" }

Write-Host "[1] 启动中继服务器 …"
$srv = Start-Process -FilePath "python" -ArgumentList "$root\服务器\relay_server.py","$Port" `
        -PassThru -WindowStyle Hidden
Start-Sleep -Milliseconds 1200
if ($srv.HasExited) { throw "relay_server.py 没能启动（端口 $Port 被占用？）" }

try {
    Write-Host "[2] 编译 test_nettcp.exe …"
    # 注意：不要给 /Fo 传以反斜杠结尾的目录（MSVC 会把 \" 当转义引号，命令行就散架了）。
    # 这里直接切到 out 目录编译，目标文件自然落在当前目录。
    $cmd = "call `"$vcvars`" >nul && cd /d `"$out`" && cl /nologo /std:c++14 /EHsc /utf-8 /O2 /I `"$net`" `"$root\tests\test_nettcp.cpp`" `"$net\NetTcp.cpp`" /Fe:test_nettcp.exe /link ws2_32.lib"
    cmd /c $cmd
    if ($LASTEXITCODE -ne 0) { throw "编译失败（退出码 $LASTEXITCODE）" }

    Write-Host "[3] 运行 …`n"
    & "$out\test_nettcp.exe" "127.0.0.1:$Port"
    $code = $LASTEXITCODE
    Write-Host "`n退出码 = $code"
    exit $code
}
finally {
    if ($srv -and -not $srv.HasExited) { Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue }
}