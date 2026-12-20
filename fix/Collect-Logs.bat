@echo off
rem Collects your logs into a zip on your Desktop (no PowerShell settings needed).
powershell -NoProfile -ExecutionPolicy Bypass -Command "Unblock-File -LiteralPath '%~dp0collect-logs.ps1'; & '%~dp0collect-logs.ps1' %*"
