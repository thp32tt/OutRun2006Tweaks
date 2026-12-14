from pathlib import Path
import re

launcher = Path("RUN-V003-FIELD-DIAG.cmd").read_text(encoding="ascii")
for component in ("OR2006C2C.exe", "dinput8.dll", "outrun-vr-host.exe", "Start-OutRun.cmd"):
    assert component in launcher, component
for clause in ('DisableDelayedExpansion', 'pushd "%~dp0"',
               'set "OUTRUN_VR_FIELD_DIAG=1"', 'set "OUTRUN_VR_FIELD_DIAG_DIR=',
               r'call ".\Start-OutRun.cmd" vr', 'mkdir', 'if errorlevel 1 goto :receipt_failed', 'goto :mkdir_failed', 'goto :reserve_session',
               'field-game.log', 'field-host.log', 'tasklist'):
    assert clause in launcher, clause
assert launcher.index('mkdir') < launcher.index('set "OUTRUN_VR_FIELD_DIAG=1"') < launcher.index(r'call ".\Start-OutRun.cmd" vr')
assert not any(bad in launcher.lower() for bad in ('taskkill', 'executionpolicy', 'setx', 'copy /', 'move /'))
labels = set(re.findall(r"(?mi)^:([a-z_]+)", launcher))
assert set(re.findall(r"(?i)goto :([a-z_]+)", launcher)) <= labels
assert re.search(r'(?im)^set "OUTRUN_VR_FILE_LOG=0"$', Path("Start-OutRun.cmd").read_text()), "launcher must not depend on broad file logging"
assert 'launcher.txt' in launcher
assert launcher.index('status=START_REQUESTED') < launcher.index(r'call ".\Start-OutRun.cmd" vr')
assert launcher.index(r'call ".\Start-OutRun.cmd" vr') < launcher.index('status=STARTER_RETURNED')
assert 'The starter exit code does not prove that VR started.' in launcher

# Never launch or create a session for an AC copy, an unverified payload or
# a process enumeration failure. Do not use CALL with an expanded parent path.
for guard in ('set "ERRORLEVEL="', 'LSS 65536 goto :bad_game',
              'goto :bad_starter', '00-AC-MANAGER.exe', 'AC-Portable', 'SHA256SUMS.txt', 'SOURCE_SHA.txt',
              'call :verify_component', 'tasklist.exe', 'if not defined FIELD_TASKLIST_OK'):
    assert guard in launcher and launcher.index(guard) < launcher.index('mkdir'), guard
assert 'certutil.exe -hashfile' in launcher
assert 'powershell' not in launcher.lower()
assert 'status=PAIR_VERIFIED' in launcher
assert 'call "%~dp0' not in launcher.lower()
assert 'default F12' in launcher and 'F10' not in launcher

print("field diagnostic launcher: paired preflight, receipt, unchanged release flags")
