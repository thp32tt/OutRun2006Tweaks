@echo off
setlocal DisableDelayedExpansion
set "OUTRUN_VR_ASSETTO_KN5_TEST="
set "OUTRUN_AC_KN5_MANAGER_PROFILE="
set "OUTRUN_AC_KN5_TARGET=2"
if /I not "%~1"=="ac-kn5-manager" (
 set "OUTRUN_VR_ASSETTO_KN5_SLOT="
 set "OUTRUN_VR_ASSETTO_KN5_CAR="
 set "OUTRUN_VR_ASSETTO_KN5_SKIN="
)
cd /d "%~dp0"

rem Never launch a global mod test from a working v0.03 install.
if not exist "%~dp0.ferrari16-isolated.json" (
 echo [EXT16] Refusing to launch outside a prepared isolated test copy.
 exit /b 87
)
if not exist "%~dp0OR2006C2C.exe" (
 echo [EXT16] Isolated game EXE missing.
 exit /b 87
)

rem KN5 profiles accept exactly one fixed argument.
if not "%~2"=="" exit /b 87
if /I "%~1"=="ac-kn5" goto MODE_VR
if /I "%~1"=="ac-kn5-manager" goto MODE_KN5_MANAGER
if /I "%~1"=="2d" goto MODE_2D
if /I "%~1"=="vr" goto MODE_VR
if not "%~1"=="" exit /b 87

echo.
echo OutRun 2006 launch mode
echo -----------------------
echo [1] 2D + FFB
echo [2] VR + FFB
echo.
choice /C 12 /N /M "Select 1 or 2: "
rem CHOICE returns 0 on cancel, 255 on error; neither is a launch request.
if errorlevel 3 exit /b 89
if errorlevel 2 goto MODE_VR
if errorlevel 1 goto MODE_2D
exit /b 89

:MODE_2D
rem The release dinput8.dll contains both the normal Tweaks/FFB code and VR.
rem Direct 2D explicitly disables only VR hooks; wheel FFB stays loaded.
rem A globally named taskkill would terminate even the working v0.03 host.
rem Fail closed instead; close any existing host manually before testing.
call :CHECK_HOST
if errorlevel 89 exit /b 89
if errorlevel 88 exit /b 88
if errorlevel 1 exit /b 89
set "OUTRUN_VR_LAUNCH=0"
set "OUTRUN_VR_FORCE_DISABLED=1"
set "OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST=0"
set "OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST=0"
set "OUTRUN_VR_FILE_LOG=0"
start "" "%~dp0OR2006C2C.exe"
exit /b 0

:MODE_KN5_MANAGER
set "OUTRUN_AC_KN5_MANAGER_PROFILE=1"
goto MODE_VR

:MODE_VR
rem EXT16-011 A5 F50-only isolated PBR/normal-map diagnostic, not a release launcher.
rem Ferrari16 private diagnostic on unmodified v0.03 VR launch settings.
rem The optional KN5 path additionally requires Windows PowerShell 5.1.
rem A globally named taskkill would terminate even the working v0.03 host.
rem Fail closed instead; close any existing host manually before testing.
call :CHECK_HOST
if errorlevel 89 exit /b 89
if errorlevel 88 exit /b 88
if errorlevel 1 exit /b 89
rem F50 private playable preflight: never start the host or game on missing inputs.
rem The runtime still validates model contents and applies its stock fallback.
if not exist "%~dp0dinput8.dll" (
 echo [EXT16] Isolated x86 DLL missing.
 exit /b 87
)
if not exist "%~dp0outrun-vr-host.exe" (
 echo [EXT16] Isolated x64 VR host missing.
 exit /b 87
)
rem Keep CALL and the refusal exit out of parenthesized CMD/OR blocks.
if /I "%~1"=="ac-kn5" goto PREFLIGHT_KN5
if defined OUTRUN_AC_KN5_MANAGER_PROFILE goto PREFLIGHT_KN5
if not exist "%~dp0ExternalCars\car_id_02.ovc" if not exist "%~dp0F50_External_Test.ovc" (
 echo [EXT16] Private F50 body missing. Supply canonical or legacy OVC in this test copy.
 exit /b 87
)
goto F50_READY

:PREFLIGHT_KN5
call :CHECK_KN5
if errorlevel 1 goto REFUSE_KN5
if not errorlevel 0 goto REFUSE_KN5
set "OUTRUN_VR_ASSETTO_KN5_TEST=1"
goto F50_READY

:REFUSE_KN5
echo [AC-KN5] Refused. Check the isolated copy, KN5 folder and PowerShell.
exit /b 87

:F50_READY
set "OUTRUN_VR_LAUNCH=1"
set "OUTRUN_VR_FORCE_DISABLED=0"
set "OUTRUN_VR_R23_PIXEL_PROBE=0"
set "OUTRUN_VR_FILE_LOG=1"
rem Ordinary PBR diagnostic: fixed-function probe OFF, independent PBR
rem admission ON. All runtime and R7 dual-eye receipts still fail closed.
rem Neither flag is enabled by the protected v0.03 release launcher.
set "OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST=0"
set "OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST=1"
if defined OUTRUN_VR_ASSETTO_KN5_TEST if not defined OUTRUN_AC_KN5_MANAGER_PROFILE (
 set "OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST=1"
 set "OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST=0"
)

rem F50 retail ID 2 (tuned alias 17), canonical ExternalCars\car_id_02.ovc.
rem Other cars stay stock. Never install into working v0.03.
rem Match the proven diagnostic startup order: prepare the OpenXR host before the
rem game process, and keep the host hidden so it cannot steal foreground focus.
rem If PowerShell host prewarm is unavailable, the DLL AutoLaunchHost path below
rem remains a fallback and uses the same transport policy.
set "OUTRUN_VR_DIRECT_TRANSPORT=1"
set "OUTRUN_VR_DIRECT_ONLY=1"
set "OUTRUN_VR_DISABLE_DESKTOP_DUPLICATION=0"
set "OUTRUN_VR_TARGET_REFRESH_HZ=0"
rem Pin physical A/B host to runtime-recommended scale (v0.03 default).
set "OUTRUN_VR_RENDER_SCALE=1.0"
set "OUTRUN_VR_CADENCE_MODE=1"
set "OUTRUN_VR_CADENCE_TARGET_HZ=0"
set "OUTRUN_VR_CADENCE_MAX_HZ=120"
set "OUTRUN_VR_CADENCE_TIMEOUT_MS=35"
set "OUTRUN_VR_HOST=%~dp0outrun-vr-host.exe"
set "OUTRUN_VR_ROOT=%~dp0"
if exist "%OUTRUN_VR_HOST%" (
 powershell.exe -NoProfile -NonInteractive -WindowStyle Hidden -Command "Start-Process -FilePath $env:OUTRUN_VR_HOST -WorkingDirectory $env:OUTRUN_VR_ROOT -WindowStyle Hidden" >nul 2>&1
)

rem A missing optional prewarm must not leave a stale failure for START.
ver >nul
start "" "%~dp0OR2006C2C.exe" ^
 -VR.Enabled=true ^
 -VR.HmdlessDebugMode=0 ^
 -VR.Stereo=true ^
 -VR.AutoLaunchHost=true ^
 -FramerateLimit=0 ^
 -FramerateFastLoad=0 ^
 -FramerateInterpolation=true ^
 -FramerateUnlockExperimental=true ^
 -VR.FrameCadenceMode=1 ^
 -VR.FrameCadenceTargetHz=0 ^
 -VR.DisableDesktopVsync=true ^
 -SkyGlowFactor=0 ^
 -VR.PreferD3D9Ex=true ^
 -VR.DirectGpuOnly=true ^
 -VR.DisableDesktopDuplication=false ^
 -Graphics.ReflectionUpdateRate=0.25 ^
 -Graphics.TransparencySupersampling=false ^
 -VR.TransparencySupersampling=false ^
 -VR.Telemetry=false ^
 -VR.RivalDx11NativeRoute=false ^
 -VR.AutoRenderResolution=false ^
 -VR.RenderWidth=2496 ^
 -VR.RenderHeight=2688 ^
 -VR.FollowGameResolution=false ^
 -VR.MirrorFitDesktop=true ^
 -VR.MirrorPreserveAspect=true ^
 -VR.UnifiedEyeMenuSource=false ^
 -VR.AntiAliasing=2 ^
 -VR.Hud1080pReference=true ^
 -VR.HudResponsiveLayout=true ^
 -VR.HudScale=0.55 ^
 -VR.MenuScale=0.75 ^
 -VR.CullingUnionFov=true ^
 -VR.CullingUnionMarginDegrees=8.0 ^
 -VR.QuestCockpitV2Enabled=true ^
 -VR.QuestCockpitV2FullCar=true ^
 -VR.QuestCockpitV2HideDriver=true ^
 -VR.QuestCockpitV2RawB0Camera=false ^
 -VR.QuestCockpitV2NativeSeatProfile=true ^
 -VR.QuestCockpitV2ApkNativeCamera=true ^
 -VR.QuestCockpitV2GlassEnabled=false ^
 -VR.QuestCockpitV2GlassHidden=false ^
 -VR.QuestCockpitV2GlassReflectionOff=true ^
 -VR.QuestCockpitV2SkyProbe=false ^
 -VR.QuestCockpitV2OccupantCorrection=true ^
 -VR.QuestCockpitV2OccupantLod0=false ^
 -VR.QuestCockpitV2F0RenderScope=true ^
 -VR.CockpitFrameProbe=false ^
 -HudInspector=false ^
 -VR.FileLogging=true ^
 -VR.ExternalFerrariTest=true ^
 -VR.ExternalFerrariTestCarId=%OUTRUN_AC_KN5_TARGET% ^
 -VR.F50ExternalModel=false ^
 -VR.ExternalFerrariNativeCallbackReplacement=true ^
 -VR.F50ExternalStabilize=false ^
 -VR.ExternalFerrariDiag=true
if errorlevel 1 exit /b 90
if not errorlevel 0 exit /b 90
exit /b 0

:CHECK_KN5
rem Never interpolate mod names in CMD. Use only local, literal paths.
rem Check the original car folder here; native worker owns model selection and content.
set "ERRORLEVEL="
set "OUTRUN_EXT16_KN5_TEST_ROOT=%~dp0"
echo [AC-KN5] Uses the original car folder, not AC physics or CSP.
if defined OUTRUN_AC_KN5_MANAGER_PROFILE (
 echo [AC-KN5] Checking the catalog selection.
) else (
 echo [AC-KN5] Requires ExternalCars\AssettoCorsa\F50.
)
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command ^
 "$ErrorActionPreference='Stop'; Set-Location -LiteralPath $env:OUTRUN_EXT16_KN5_TEST_ROOT;" ^
 "function Checked($p,$dir){$x=Get-Item -LiteralPath $p -Force; if(($x.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $x.PSIsContainer -ne $dir -or $x.FullName.Length -ge 260){throw 'Invalid path, link or wrong file type'}; return $x};" ^
 "$root=[IO.Path]::GetFullPath($env:OUTRUN_EXT16_KN5_TEST_ROOT).TrimEnd('\','/'); $m=Get-Content -LiteralPath (Join-Path $root '.ferrari16-isolated.json') -Raw | ConvertFrom-Json;" ^
 "if($m.Schema -ne 1 -or $m.Purpose -ne 'FERRARI16_ISOLATED_V003_TEST_COPY' -or $m.TestRoot -ne $root -or !$m.SourceRoot -or $m.SourceRoot -eq $root){throw 'Invalid isolated marker'};" ^
 "foreach($p in 'ExternalCars','ExternalCars\AssettoCorsa'){ $base=Checked (Join-Path $root $p) $true };" ^
 "$managed=$env:OUTRUN_AC_KN5_MANAGER_PROFILE -eq '1'; if($managed){ $slotText=$env:OUTRUN_VR_ASSETTO_KN5_SLOT; $leaf=$env:OUTRUN_VR_ASSETTO_KN5_CAR; if($slotText -cnotmatch '\A([0-9]|1[0-4]|28)\z' -or $leaf -cnotmatch '\A[A-Za-z0-9_-]{1,96}\z' -or $leaf -match '\A(con|prn|aux|nul|com[0-9]|lpt[0-9]|collider)\z'){throw 'Invalid AC slot or car folder'}; $slot=[int]$slotText; $base=Checked (Join-Path $root 'ExternalCars\AssettoCorsa\Cars') $true; $car=Checked (Join-Path $base.FullName $leaf) $true } else { $base=Checked (Join-Path $root 'ExternalCars\AssettoCorsa\F50') $true; $items=@(Get-ChildItem -LiteralPath $base.FullName -Force | Select-Object -First 2); if($items.Count -ne 1){throw 'Supply exactly one original AC car folder inside F50'}; $car=Checked $items[0].FullName $true };" ^
 "$loose=Join-Path $car.FullName 'data'; if(Get-Item -LiteralPath $loose -Force -ErrorAction SilentlyContinue){ $data=Checked $loose $true; $instrument=Checked (Join-Path $data.FullName 'analog_instruments.ini') $false; $limit=64KB } else { $instrument=Checked (Join-Path $car.FullName 'data.acd') $false; $limit=16MB };" ^
 "if(!$instrument.Length -or $instrument.Length -gt $limit){throw 'Invalid AC instrument data size'};" ^
 "Write-Host '[AC-KN5] Car folder and instrument file found. Check the game log for model and instrument compatibility.'; if($managed){exit (30+$slot)}; exit 0"
set "OUTRUN_AC_KN5_CHECK_CODE=%errorlevel%"
if defined OUTRUN_AC_KN5_MANAGER_PROFILE goto CHECK_KN5_MANAGER_STATUS
if not "%OUTRUN_AC_KN5_CHECK_CODE%"=="0" exit /b 87
exit /b 0

:CHECK_KN5_MANAGER_STATUS
rem The only successful manager return codes encode a canonical value checked
rem by PowerShell. Subtract that fixed offset; never expand untrusted input.
if %OUTRUN_AC_KN5_CHECK_CODE% LSS 30 exit /b 87
if %OUTRUN_AC_KN5_CHECK_CODE% GTR 58 exit /b 87
set /a "OUTRUN_AC_KN5_TARGET=%OUTRUN_AC_KN5_CHECK_CODE%-30" >nul
if %OUTRUN_AC_KN5_TARGET% GTR 14 if not "%OUTRUN_AC_KN5_TARGET%"=="28" exit /b 87
exit /b 0

:CHECK_HOST
rem FOR /F consumes CSV image names plus an explicit successful-scan marker.
rem The marker is emitted only if TASKLIST succeeds; a failed query must
rem never be treated as proof that the v0.03 game and host are absent.
rem A game can exist before its host starts or while running in 2D.
rem Enumerate both images in one snapshot; do not terminate either process.
set "EXT16_HOST_SCAN_OK="
set "EXT16_HOST_FOUND="
set "EXT16_GAME_FOUND="
for /f "tokens=1 delims=," %%P in ('tasklist /FO CSV /NH 2^>nul ^&^& echo EXT16_TASKLIST_OK') do (
 if /I "%%~P"=="outrun-vr-host.exe" set "EXT16_HOST_FOUND=1"
 if /I "%%~P"=="OR2006C2C.exe" set "EXT16_GAME_FOUND=1"
 if "%%~P"=="EXT16_TASKLIST_OK" set "EXT16_HOST_SCAN_OK=1"
)
if not defined EXT16_HOST_SCAN_OK (
 echo [EXT16] Cannot verify game and VR host absence. Refusing isolated launch.
 exit /b 89
)
if defined EXT16_GAME_FOUND (
 echo [EXT16] Another OutRun game is running. Close it before isolated testing.
 exit /b 88
)
if defined EXT16_HOST_FOUND (
 echo [EXT16] Another VR host is running. Close it before isolated testing.
 exit /b 88
)
exit /b 0