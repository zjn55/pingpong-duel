@echo off
chcp 65001 >nul
title 乒乓对决 - 一键开房
cd /d "%~dp0"
if not exist "%~dp0服务器\一键开房.bat" (
  echo 缺少 服务器\一键开房.bat，请确认压缩包是完整解压的。
  pause >nul
  exit /b 1
)
call "%~dp0服务器\一键开房.bat" %*