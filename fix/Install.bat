@echo off
rem Runs install.ps1 without needing to change PowerShell settings.
powershell -NoProfile -ExecutionPolicy Bypass -Command "Get-ChildItem -LiteralPath '%~dp0' -Recurse | Unblock-File; & '%~dp0install.ps1' %*"
if errorlevel 1 pause
