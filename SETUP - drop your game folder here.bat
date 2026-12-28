@echo off
rem Drop the folder of your own copy of the PC game on this file. It only remembers where it is.
rem The work is in scripts\setup.ps1. The raw command line is passed because of names with "&".
setlocal DisableDelayedExpansion
set "OPENUSM_ARG=%~1"
set "OPENUSM_HERE=%~dp0"
set "OPENUSM_SETUP=1"
setlocal EnableDelayedExpansion
set "OPENUSM_RAW=!cmdcmdline!"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "!OPENUSM_HERE!scripts\setup.ps1"
rem "exit" and not "exit /b": the console must not go on with what follows an "&" in the name.
exit !errorlevel!
