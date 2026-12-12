@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || goto :bad_root
title OutRun 2006 VR - Field diagnostics
for %%F in (OR2006C2C.exe Start-OutRun.cmd dinput8.dll outrun-vr-host.exe) do (
    if not exist "%~dp0%%F" (
        echo Missing %%F. Use a separate v0.03 game copy and install both diagnostic binaries.
        goto :failed
    )
)
tasklist /NH /FI "IMAGENAME eq OR2006C2C.exe" | find /I "OR2006C2C.exe" >nul
if not errorlevel 1 goto :already_running
tasklist /NH /FI "IMAGENAME eq outrun-vr-host.exe" | find /I "outrun-vr-host.exe" >nul
if not errorlevel 1 goto :already_running
set "OUTRUN_VR_FIELD_DIAG_DIR=%~dp0FieldDiag\run-%RANDOM%-%RANDOM%-%RANDOM%"
mkdir "%OUTRUN_VR_FIELD_DIAG_DIR%" 2>nul
if errorlevel 1 goto :mkdir_failed
set "OUTRUN_VR_FIELD_DIAG=1"
echo.
echo Test one race: countdown, take the headset off and put it back on during the race,
echo then check the sky at the next transition and at the finish.
echo After rewearing, look straight ahead before pressing F10.
echo.
echo After closing the game, send only field-game.log and field-host.log from:
echo "%OUTRUN_VR_FIELD_DIAG_DIR%"
echo.
call "%~dp0Start-OutRun.cmd" vr
if errorlevel 1 goto :failed
echo This window can be closed. The game and host write the logs independently.
pause
popd
exit /b 0

:already_running
echo Close the running game and VR host before diagnostic launch. Nothing was stopped.
goto :failed
:mkdir_failed
echo Could not create the diagnostic directory. Use a writable v0.03 game copy.
:failed
pause
popd
exit /b 1
:bad_root
echo Could not open the game folder.
pause
exit /b 1
