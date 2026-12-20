@echo off
rem The C++ arena played through the website on this PC (hand test): builds, starts PostgreSQL, the website on
rem http://127.0.0.1:8080 and the arena server, opens the browser. Ctrl+C or closing the window stops all.
rem `play-site.bat --short` ends the first match 30 s after you appear. Details: scripts\platform\play_site.mjs
node "%~dp0scripts\platform\play_site.mjs" %*
if errorlevel 1 pause
