@echo off
chcp 65001 >nul
title 乒乓对决 - 中继服务器
cd /d "%~dp0"
echo 正在启动中继服务器（关掉这个黑窗口就等于关掉服务器）...
echo.
python relay_server.py 45679
echo.
echo 服务器已停止。按任意键关闭窗口。
pause >nul