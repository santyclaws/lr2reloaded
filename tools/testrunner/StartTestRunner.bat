@echo off
rem Starts the LR2 test runner as administrator (one UAC prompt).
powershell -NoProfile -Command "Start-Process powershell -Verb RunAs -ArgumentList '-NoProfile','-ExecutionPolicy','Bypass','-NoExit','-File','\"%~dp0TestRunner.ps1\"'"
