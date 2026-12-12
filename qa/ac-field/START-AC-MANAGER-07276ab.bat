@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "PSModulePath=%SystemRoot%\System32\WindowsPowerShell\v1.0\Modules"
pushd "%~dp0" || goto :bad_root
if not exist "%~dp0OR2006C2C.exe" goto :missing_install
if not exist "%~dp0.ferrari16-isolated.json" goto :missing_install
if not exist "%~dp0MANAGE-ASSETTO-CARS.ps1" goto :missing_install
set "AC_PS=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if not exist "%AC_PS%" goto :missing_ps
"%AC_PS%" -NoProfile -STA -ExecutionPolicy Bypass -File "%~dp0MANAGE-ASSETTO-CARS.ps1"
set "AC_EXIT=%ERRORLEVEL%"
if not "%AC_EXIT%"=="0" (
    echo Manager failed. Copy the error above.
    pause
)
popd
exit /b %AC_EXIT%
:missing_install
echo Use this BAT in the installed isolated AC test copy, beside OR2006C2C.exe and MANAGE-ASSETTO-CARS.ps1.
echo Do not place it in the LAUNCHERS staging folder.
pause
popd
exit /b 2
:missing_ps
echo Windows PowerShell was not found.
pause
popd
exit /b 3
:bad_root
echo Could not open the game folder.
pause
exit /b 4
