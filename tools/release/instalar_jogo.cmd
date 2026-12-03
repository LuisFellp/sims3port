@echo off
rem Drag the game's .apk and .obb onto this file (or pass them as arguments).
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0instalar_jogo.ps1" %*
pause
