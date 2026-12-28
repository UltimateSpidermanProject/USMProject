@echo off
rem Builds the game, launcher, movie helper and mod manager. Run BUILD.bat all to include tests and tools.
rem The work is in scripts\build_windows.ps1.
setlocal DisableDelayedExpansion
title USMProject
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build_windows.ps1" %1
set "RESULT=%errorlevel%"
if not defined OPENUSM_NO_PAUSE (
  echo Press any key to close . . .
  pause >nul
)
exit /b %RESULT%
