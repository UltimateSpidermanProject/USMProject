@echo off
rem Opens the mod manager.
setlocal DisableDelayedExpansion
if not exist "%~dp0modtool\bin\OpenUSMMods.exe" (
  echo   The mod manager is not built yet: double-click BUILD.bat.
  echo   Falta compilar el gestor de mods: doble clic en BUILD.bat.
  pause
  exit /b 1
)
start "" /D "%~dp0modtool\bin" "%~dp0modtool\bin\OpenUSMMods.exe"
exit /b 0
