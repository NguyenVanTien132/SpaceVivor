@echo off
cd /d "%~dp0"
if not exist "build-demo\Release\SpaceVivor-Demo.exe" (
 echo Demo build missing. Run scripts\build.ps1 -Preset demo first.
 pause
 exit /b 1
)
"build-demo\Release\SpaceVivor-Demo.exe"
