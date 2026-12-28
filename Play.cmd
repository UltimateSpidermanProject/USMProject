@echo off
rem Starts the game.   Play.cmd [original or remaster]
setlocal DisableDelayedExpansion
if not "%~1"=="" goto direct
if defined OPENUSM_DRY_RUN goto direct
if not exist "%~dp0USMProject.exe" powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0launcher\build.ps1"
if not exist "%~dp0USMProject.exe" (pause & exit /b 1)
start "" "%~dp0USMProject.exe"
exit /b 0
:direct
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\play.ps1" %1
if errorlevel 1 pause
exit /b %errorlevel%
