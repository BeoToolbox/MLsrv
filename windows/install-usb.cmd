@echo off
rem One-time USB setup for the B&O BeoPort: double-click this file and answer the Windows prompt with Yes.
rem It starts install-usb.ps1 with administrator rights; no PowerShell settings are needed.

net session >nul 2>&1
if errorlevel 1 (
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install-usb.ps1"
echo.
pause
