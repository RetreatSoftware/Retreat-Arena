@echo off
rem One command for the local network: builds the game and its browser page, then a server that also serves the page
rem (players open the printed address in Chrome or Edge). Details: scripts\play.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\play.ps1" -Lan %*
if errorlevel 1 pause
