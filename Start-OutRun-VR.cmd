@echo off
if /I "%~1"=="diag" (
 call "%~dp0Start-OutRun.cmd" vr diag
) else (
 call "%~dp0Start-OutRun.cmd" vr
)
