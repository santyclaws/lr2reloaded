@echo off
rem LR2 Reloaded - text version of the launcher
title LR2 Reloaded
color 0F
mode con: cols=100 lines=45
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Play.ps1"
if errorlevel 1 pause
