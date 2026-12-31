@echo off
rem Starts a built game for recomplauncher.json: Play.cmd gta1 (GTA2 is built on macOS only).
if /i "%~1"=="gta2" (
  echo GTA2 is built on macOS only; see docs/macos.md.
  exit /b 1
)
cd /d "%~dp0game\extracted_full\WINO" || exit /b 1
"%~dp0build\bin\Release\gta1.exe" "Grand Theft Auto.exe"
