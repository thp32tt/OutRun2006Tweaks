@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Do not let an inherited ERRORLEVEL variable hide the starter return code.
set "ERRORLEVEL="
pushd "%~dp0" || goto :bad_root
title OutRun 2006 VR - Field diagnostics
for %%F in (OR2006C2C.exe Start-OutRun.cmd dinput8.dll outrun-vr-host.exe) do (
    if not exist "%~dp0%%F" (
        echo Missing %%F. Use a separate v0.03 game copy and install both diagnostic binaries.
        goto :failed
    )
)
if exist "00-AC-MANAGER.exe" goto :ac_folder
if exist "00-START-AC.bat" goto :ac_folder
if exist "AC-Portable\" goto :ac_folder
for %%F in (SHA256SUMS.txt SOURCE_SHA.txt) do (
    if not exist "%%F" (
        echo Missing %%F. Extract all six files from the same general test ZIP.
        goto :failed
    )
)
rem Reject directories and obvious truncation before host prewarm. This
rem is a sanity check, not an allowlist or a full validation of game files.
if exist "OR2006C2C.exe\" goto :bad_game
for %%F in (OR2006C2C.exe) do if %%~zF LSS 65536 goto :bad_game
if exist "Start-OutRun.cmd\" goto :bad_starter
for %%F in (Start-OutRun.cmd) do if "%%~zF"=="0" goto :bad_starter
rem Count rows without evaluating any text from the manifest as a command.
set "FIELD_ROWS=0"
for /f "usebackq delims=" %%L in ("SHA256SUMS.txt") do set /a FIELD_ROWS+=1 >nul
if not "%FIELD_ROWS%"=="3" goto :bad_manifest
for %%F in (dinput8.dll outrun-vr-host.exe SOURCE_SHA.txt) do (
    call :verify_component %%F
    if errorlevel 2 goto :hash_unavailable
    if errorlevel 1 (
        echo SHA-256 mismatch: %%F. Extract the entire general test ZIP into a clean v0.03 copy.
        goto :failed
    )
)
rem Check both names in one snapshot. Never continue on a failed process listing.
set "FIELD_TASKLIST_OK="
for /f "tokens=1 delims=," %%P in ('%SystemRoot%\System32\tasklist.exe /NH /FO CSV 2^>nul') do (
    if /I "%%~P"=="OR2006C2C.exe" goto :already_running
    if /I "%%~P"=="outrun-vr-host.exe" goto :already_running
    if /I "%%~P"=="cmd.exe" set "FIELD_TASKLIST_OK=1"
)
if not defined FIELD_TASKLIST_OK goto :tasklist_failed
rem Separate CMD processes can start with identical random sequences. An
rem existing run is never reused. Use relative paths for all file operations.
set "FIELD_PREFIX=FieldDiag\run-%RANDOM%-%RANDOM%-%RANDOM%"
set "FIELD_ATTEMPT=0"
:reserve_session
set /a FIELD_ATTEMPT+=1 >nul
if %FIELD_ATTEMPT% GTR 64 goto :mkdir_failed
set "FIELD_SESSION=%FIELD_PREFIX%-%FIELD_ATTEMPT%"
if exist "%FIELD_SESSION%" goto :reserve_session
mkdir "%FIELD_SESSION%" 2>nul
if errorlevel 1 (
    if exist "%FIELD_SESSION%" goto :reserve_session
    goto :mkdir_failed
)
set "OUTRUN_VR_FIELD_DIAG_DIR=%~dp0%FIELD_SESSION%"
set "OUTRUN_VR_FIELD_DIAG=1"
set "OUTRUN_VR_FIELD_RECEIPT=%FIELD_SESSION%\launcher.txt"
>"%OUTRUN_VR_FIELD_RECEIPT%" echo status=START_REQUESTED
if errorlevel 1 goto :receipt_failed
>>"%OUTRUN_VR_FIELD_RECEIPT%" echo status=PAIR_VERIFIED
if errorlevel 1 goto :receipt_failed
type "SOURCE_SHA.txt" >>"%OUTRUN_VR_FIELD_RECEIPT%"
if errorlevel 1 goto :receipt_failed
echo.
echo Test one race: countdown, take the headset off and put it back on during the race,
echo then check the sky at the next transition and at the finish.
echo Observe rewear alignment before using manual recenter (default F12).
echo.
echo After closing the game, send only field-game.log and field-host.log from:
echo "%OUTRUN_VR_FIELD_DIAG_DIR%"
echo.
call ".\Start-OutRun.cmd" vr
set "OUTRUN_VR_STARTER_CODE=%ERRORLEVEL%"
>>"%OUTRUN_VR_FIELD_RECEIPT%" echo status=STARTER_RETURNED code=%OUTRUN_VR_STARTER_CODE%
if not "%OUTRUN_VR_STARTER_CODE%"=="0" goto :failed
echo The starter exit code does not prove that VR started.
echo Once the game is visible, this console can be closed. Logs are independent.
pause
popd
exit /b 0

:verify_component
rem Only fixed ASCII leaf names reach this routine. Ignore the localized heading.
set "FIELD_DIGEST="
for /f "skip=1 delims=" %%H in ('%SystemRoot%\System32\certutil.exe -hashfile "%~1" SHA256 2^>nul') do if not defined FIELD_DIGEST set "FIELD_DIGEST=%%H"
if not defined FIELD_DIGEST exit /b 2
set "FIELD_DIGEST=%FIELD_DIGEST: =%"
if "%FIELD_DIGEST:~63,1%"=="" exit /b 2
if not "%FIELD_DIGEST:~64%"=="" exit /b 2
for /f "delims=0123456789abcdefABCDEF" %%X in ("%FIELD_DIGEST%") do exit /b 2
"%SystemRoot%\System32\findstr.exe" /I /L /X /C:"%FIELD_DIGEST%  %~1" "SHA256SUMS.txt" >nul
if errorlevel 2 exit /b 2
if errorlevel 1 exit /b 1
exit /b 0

:bad_game
echo Invalid OR2006C2C.exe. Check file access and use a complete v0.03 game copy.
goto :failed
:bad_starter
echo Invalid Start-OutRun.cmd. Restore the original v0.03 starter.
goto :failed
:ac_folder
echo AC Manager files detected. Use a separate clean v0.03 copy for this general test.
goto :failed
:bad_manifest
echo Invalid SHA256SUMS.txt. Extract all six files from the same general test ZIP.
goto :failed
:hash_unavailable
echo Windows could not verify SHA-256. Check file access and the built-in CertUtil and FindStr tools.
goto :failed
:tasklist_failed
echo Windows could not check running games and hosts. Nothing was started.
goto :failed
:already_running
echo Close the running game and VR host before diagnostic launch. Nothing was stopped.
goto :failed
:receipt_failed
echo Could not write launcher.txt in the new diagnostic folder.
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
