@echo off
cd /d "%~dp0"
if not exist "build\Release\SpaceVivor.exe" (
 echo Release build missing. Run scripts\build.ps1 first.
 pause
 exit /b 1
)
"build\Release\SpaceVivor.exe"
