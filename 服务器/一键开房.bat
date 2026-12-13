@echo off
chcp 65001 >nul
title 乒乓对决 - 一键开房
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0一键开房.ps1" %*
if errorlevel 1 (
  echo.
  echo 出错了，按任意键关闭窗口。
  pause >nul
)