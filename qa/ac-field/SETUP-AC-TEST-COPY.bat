@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "PSModulePath=%SystemRoot%\System32\WindowsPowerShell\v1.0\Modules"
pushd "%~dp0" || exit /b 1
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0INSTALL-AC-TEST-COPY.ps1"
set "AC_RESULT=%ERRORLEVEL%"
if not "%AC_RESULT%"=="0" echo Setup stopped. Copy the first error above.
pause
popd
exit /b %AC_RESULT%
