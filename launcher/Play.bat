@echo off
rem LR2 Reloaded - opens the launcher window (Play-Console.bat = the text version)
if not exist "%~dp0LR2Common.ps1" (
    echo LR2Common.ps1 is missing - copy every file of the mod into the game folder, then try again.
    pause
    exit /b 1
)
start "" powershell -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "%~dp0Launcher.ps1"
