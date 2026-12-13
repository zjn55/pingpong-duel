# 打包脚本：把 build\Release 里的 exe / 资源 + 中继服务器整理成可以直接发给别人的 zip
# 用法：先编译（cmake --build build --config Release），再在工程根运行 pwsh -NoProfile -File 打包.ps1

$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$rel  = Join-Path $root "build\Release"
$out  = Join-Path $root "乒乓对决"
$zip  = Join-Path $root "乒乓对决.zip"

if (-not (Test-Path (Join-Path $rel "PingPongDuel.exe"))) { throw "没找到 build\Release\PingPongDuel.exe，先编译" }

# 0. 每次打包从空目录开始，避免旧文件残留
if (Test-Path $out) { Remove-Item $out -Recurse -Force }

# 1. 资源整目录镜像（assets 里的贴图/音效会随功能增加，必须整份覆盖，不能只拷 exe）
robocopy (Join-Path $rel "assets")  (Join-Path $out "assets")  /MIR /NFL /NDL /NJH /NJS | Out-Null
robocopy (Join-Path $rel "shaders") (Join-Path $out "shaders") /MIR /NFL /NDL /NJH /NJS | Out-Null

# 2. 程序本体 + 它运行时需要的 DLL
Copy-Item (Join-Path $rel "PingPongDuel.exe") $out -Force
Copy-Item (Join-Path $rel "glfw3.dll")        $out -Force
foreach ($d in @("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll")) {
    # 优先用 build 目录里 MSVC 自己带的那份，没有就取系统目录的（同版本可分发）
    $p = Join-Path $rel $d
    if (-not (Test-Path $p)) { $p = Join-Path "C:\Windows\System32" $d }
    if (Test-Path $p) { Copy-Item $p $out -Force }
}

# 3. 中继服务器 + 启动脚本 + 说明（异地联机要用）
$srvOut = Join-Path $out "服务器"
New-Item -ItemType Directory -Force -Path $srvOut | Out-Null
Copy-Item (Join-Path $root "服务器\relay_server.py") $srvOut -Force
Copy-Item (Join-Path $root "服务器\启动中继.bat")    $srvOut -Force
Copy-Item (Join-Path $root "服务器\一键开房.bat")    $srvOut -Force
Copy-Item (Join-Path $root "服务器\一键开房.ps1")    $srvOut -Force
Copy-Item (Join-Path $root "远程联机使用说明.md")    $out  -Force
# 根目录放一个快捷入口，解压后双击就能开房，不用进 服务器 文件夹
Copy-Item (Join-Path $root "一键开房.bat")          $out  -Force

# 4. 压缩（顶层带一个文件夹，解压后不会散落一地）
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path $out -DestinationPath $zip -CompressionLevel Optimal

$size = [math]::Round((Get-Item $zip).Length / 1MB, 2)
$cnt  = (Get-ChildItem $out -Recurse -File).Count
Write-Output "打包完成：$zip  ($size MB, 共 $cnt 个文件)"