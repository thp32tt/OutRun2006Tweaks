@echo off
setlocal EnableExtensions DisableDelayedExpansion
echo [AC] OutRun VR - Assetto Corsa 07276ab Direct v2
if /I not "%~dp0"=="I:\game\OutRun_vr_1\" goto wrong
if not exist "%~dp0AC-KIT-07276ab\direct.ps1" goto missing
set "PSModulePath=%SystemRoot%\System32\WindowsPowerShell\v1.0\Modules"
set "ERRORLEVEL="
echo [AC] Starting local checks. No game folder will be created.
pushd "%SystemRoot%\System32" || goto missing
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -STA -ExecutionPolicy Bypass -File "%~dp0AC-KIT-07276ab\direct.ps1"
set "rc=%ERRORLEVEL%"
popd
if "%rc%"=="0" exit /b 0
echo [AC] Stopped. Keep the error above. Code: %rc%
pause
exit /b %rc%
:wrong
echo [AC] Extract this ZIP directly into I:\game\OutRun_vr_1 and open 00-START-AC.bat there.
pause
exit /b 2
:missing
echo [AC] Missing AC kit or Windows system folder. Extract the entire ZIP.
pause
exit /b 3
