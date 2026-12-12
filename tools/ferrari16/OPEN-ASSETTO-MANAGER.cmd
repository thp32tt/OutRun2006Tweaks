@echo off
setlocal DisableDelayedExpansion
rem The signed-in user's PowerShell execution policy remains in effect.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -STA -File "%~dp0MANAGE-ASSETTO-CARS.ps1"
if errorlevel 1 goto FAILED
if not errorlevel 0 goto FAILED
exit /b 0
:FAILED
echo [AC] Manager unavailable. Check the isolated installation and PowerShell message above.
pause
exit /b 87
