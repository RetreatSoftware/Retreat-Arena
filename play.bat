@echo off
rem Builds the game (native-release), then runs a local server and one client window (`play.bat -ClientCount 2` for two). Details: scripts\play.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\play.ps1" %*
if errorlevel 1 pause
