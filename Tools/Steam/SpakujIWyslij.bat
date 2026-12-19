@echo off
title Tree of Legends - Steam
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0PackAndUpload.ps1" %*
echo.
pause
