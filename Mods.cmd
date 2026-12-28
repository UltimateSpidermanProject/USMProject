@echo off
rem Opens the mod manager.
setlocal DisableDelayedExpansion
set "manager=%~dp0modtool\bin\USMProjectMods.exe"
if not exist "%manager%" set "manager=%~dp0modtool\bin\OpenUSMMods.exe"
if not exist "%manager%" (
  echo   The mod manager is not built yet: double-click BUILD.bat.
  echo   Falta compilar el gestor de mods: doble clic en BUILD.bat.
  pause
  exit /b 1
)
start "" /D "%~dp0modtool\bin" "%manager%"
exit /b 0
