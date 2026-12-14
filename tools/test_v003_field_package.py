"""Windows CI: run the staged CMD against a no-launch stub, never executing a game or XR binary."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess as sp
import sys
import tempfile

entry = 'RUN-V003-FIELD-DIAG.cmd'
payload = ('dinput8.dll', 'outrun-vr-host.exe', 'SOURCE_SHA.txt')
manifest = 'SHA256SUMS.txt'


def stage(folder, sha):
    assert re.fullmatch('[0-9a-f]{40}', sha)
    assert {p.name for p in folder.iterdir()} == {*payload, entry, manifest, 'HOTFIX_TEST.md'}
    images = {p.name: p.read_bytes() for p in folder.iterdir()}
    assert images['SOURCE_SHA.txt'].decode('ascii').strip() == sha
    expected = [hashlib.sha256(images[name]).hexdigest() + '  ' + name for name in payload]
    assert images[manifest].decode('ascii').splitlines() == expected
    for name in payload[:2]:
        assert sha[:12].encode('ascii') in images[name], name
    return images


def check(images, sha, parent):
    root = parent / '\uc544\uc6c3\ub7f0 ! & (spaces) [100%] %QA_ALIAS%'
    root.mkdir()
    for name, data in images.items():
        (root / name).write_bytes(data)
    game = root / 'OR2006C2C.exe'
    starter = root / 'Start-OutRun.cmd'
    starter.write_bytes(
        b'@echo off\r\nif /I not "%~1"=="vr" exit /b 8\r\n'
        b'if not "%OUTRUN_VR_FIELD_DIAG%"=="1" exit /b 9\r\n'
        b'>starter.called echo called\r\nexit /b %QA_RC%\r\n')
    (root / 'OutRun2006Tweaks.ini').write_bytes(b'[VR]\r\nFileLogging=false\r\n')
    marker = root / 'starter.called'
    out = root / 'FieldDiag'
    system = Path(os.environ['SystemRoot']) / 'System32'
    cmd = str(system / 'cmd.exe')
    env = dict(os.environ, PATH=str(system), QA_ALIAS='must-not-reexpand', QA_RC='0')
    assert not shutil.which('powershell.exe', path=env['PATH'])

    def run():
        return sp.run([cmd, '/d', '/v:off', '/c', entry], cwd=root, env=env,
                      input=b'x\r\n', stdout=sp.PIPE, stderr=sp.STDOUT, timeout=30)

    def block(note):
        r = run()
        assert r.returncode == 1 and note in r.stdout, (r.returncode, note, r.stdout)
        assert not out.exists() and not marker.exists(), note

    # The previous mock game was a 17-byte text file; the real starter
    # prewarms a VR host even if that game cannot start. Keep the original
    # as a negative control. Never execute the surrogate EXE in this fixture.
    block(b'Missing OR2006C2C.exe')
    game.mkdir()
    block(b'Invalid OR2006C2C.exe')
    game.rmdir()
    for malformed in (b'not an executable', b'MZ' + bytes(1022), bytes(65535)):
        game.write_bytes(malformed)
        block(b'Invalid OR2006C2C.exe')
    game.write_bytes(bytes(65536))  # inclusive length boundary; never executed
    original = starter.read_bytes()
    starter.unlink()
    block(b'Missing Start-OutRun.cmd')
    starter.mkdir()
    block(b'Invalid Start-OutRun.cmd')
    starter.rmdir()
    starter.write_bytes(b'')
    block(b'Invalid Start-OutRun.cmd')
    starter.write_bytes(original)

    for name in (manifest, 'SOURCE_SHA.txt'):
        (root / name).unlink()
        block(b'Missing ' + name.encode('ascii'))
        (root / name).write_bytes(images[name])
    for name in payload:
        (root / name).write_bytes(bytes([images[name][0] ^ 1]) + images[name][1:])
        block(b'SHA-256 mismatch: ' + name.encode('ascii'))
        (root / name).write_bytes(images[name])
    (root / manifest).write_bytes(images[manifest] + images[manifest].splitlines()[0] + b'\r\n')
    block(b'Invalid SHA256SUMS.txt')
    (root / manifest).write_bytes(images[manifest])
    for name in ('00-AC-MANAGER.exe', '00-START-AC.bat'):
        (root / name).write_bytes(b'AC marker')
        block(b'AC Manager')
        (root / name).unlink()
    portable = root / 'AC-Portable'
    portable.mkdir()
    block(b'AC Manager')
    portable.rmdir()

    # Keep each inert process alive on stdin; the launcher must refuse and not kill it.
    locks = parent / 'locks'
    locks.mkdir()
    for name in ('OR2006C2C.exe', 'outrun-vr-host.exe'):
        copy = shutil.copyfile(cmd, locks / name)
        with sp.Popen([str(copy), '/d', '/q', '/k'], cwd=locks, stdin=sp.PIPE,
                      stdout=sp.DEVNULL, stderr=sp.DEVNULL) as proc:
            try:
                block(b'Close the running game and VR host')
                assert proc.poll() is None
            finally:
                proc.communicate(b'exit\r\n', timeout=10)

    before = {p.name: p.read_bytes() for p in root.iterdir()}
    # Same-seed launches (or a defined RANDOM environment variable) must not
    # overwrite the previous session or fail because its directory exists.
    env['RANDOM'] = '5173'
    env['ERRORLEVEL'] = '0'  # an inherited value must not conceal exit 17
    seen = set()
    for code in (0, 17):
        env['QA_RC'] = str(code)
        r = run()
        assert r.returncode == int(code != 0) and marker.is_file(), (code, r.returncode, marker.exists(), sorted(p.name for p in out.glob('run-*')), r.stdout)
        marker.unlink()
        new, = set(out.glob('run-*')) - seen
        seen.add(new)
        receipt = (new / 'launcher.txt').read_text('ascii').splitlines()
        assert sha in receipt and 'status=PAIR_VERIFIED' in receipt
        assert 'status=STARTER_RETURNED code=' + str(code) in receipt
        assert {p.name: p.read_bytes() for p in root.iterdir() if p.is_file()} == before
    print('PASS staged field CMD: eight invalid base cases, two missing files, three mismatches, duplicate row, '
          'three AC markers, two active processes, success and failed starter despite inherited ERRORLEVEL; '
          'Korean/metacharacter path, no PowerShell, payload and INI unchanged. No game or HMD.')


if __name__ == '__main__':
    if sys.platform != 'win32' or not __debug__:
        raise SystemExit('Windows with assertions enabled required')
    overlay, stamp = sys.argv[1:]
    packaged = stage(Path(overlay), stamp)
    with tempfile.TemporaryDirectory(prefix='field-check-') as tmp:
        check(packaged, stamp, Path(tmp))
