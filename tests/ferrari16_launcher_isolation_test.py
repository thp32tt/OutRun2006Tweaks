#!/usr/bin/env python3
"""Ferrari16 isolated launch gates: actual scripts and negative fixtures."""
from pathlib import Path
import unittest
import json
import os
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1] / "tools/ferrari16"
LAUNCHERS = (
    "RUN-FERRARI16-V003-ALL-CARS.cmd",
    "RUN-FERRARI16-V003-ALL-CARS-TRACE.cmd",
    "RUN-FERRARI16-V003-MODEL-OFF.cmd",
    "RUN-FERRARI16-V003-PBR-TRACE.cmd",
    "RUN-FERRARI16-V003-ALL-CARS-PBR-TRACE.cmd",
    "RUN-FERRARI16-V003-MODEL-OFF-TRACE.cmd",
)
MARKER = 'if not exist "%~dp0.ferrari16-isolated.json"'
EXPECTED = {
    "RUN-FERRARI16-V003-ALL-CARS.cmd": "-VR.ExternalFerrariTest=true",
    "RUN-FERRARI16-V003-ALL-CARS-TRACE.cmd": "-VR.ExternalFerrariTest=true",
    "RUN-FERRARI16-V003-MODEL-OFF.cmd": "-VR.ExternalFerrariTest=false",
    "RUN-FERRARI16-V003-PBR-TRACE.cmd": "OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST=1",
    "RUN-FERRARI16-V003-ALL-CARS-PBR-TRACE.cmd": "OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST=1",
    "RUN-FERRARI16-V003-MODEL-OFF-TRACE.cmd": "-VR.ExternalFerrariTest=false",
}

def is_isolated_launcher(source):
    low = source.lower()
    marker_at = low.find(MARKER.lower())
    launch_at = low.find('start "" "%~dp0or2006c2c.exe"')
    return (marker_at >= 0 and launch_at > marker_at
            and 'taskkill /im outrun-vr-host.exe' not in low
            and low.count("call :check_host") == 2
            and low.count("if errorlevel 89 exit /b 89") == 2
            and low.count("if errorlevel 88 exit /b 88") == 2
            and low.count("if errorlevel 1 exit /b 89") == 2
            and low.count('tasklist /fo csv /nh') == 1
            and 'set "ext16_game_found="' in low
            and 'if /i "%%~p"=="or2006c2c.exe" set "ext16_game_found=1"' in low
            and 'if defined ext16_game_found (' in low
            and "^&^& echo ext16_tasklist_ok" in low
            and "if not defined ext16_host_scan_ok (" in low
            and 'exit /b 87' in low and 'exit /b 88' in low)

def choice_dispatch(source):
    """Extract the actual launcher's post-CHOICE branch, not a copied policy."""
    lines = source.splitlines()
    start = lines.index('choice /C 12 /N /M "Select 1 or 2: "')
    end = lines.index(":MODE_2D")
    return [line.strip() for line in lines[start + 1:end]
            if line.strip() and not line.strip().lower().startswith("rem ")]


def simulate_choice(source, status):
    """Model the exact CMD IF ERRORLEVEL >= dispatch; reject unknown syntax."""
    for line in choice_dispatch(source):
        match = re.fullmatch(r"if errorlevel (\d+) (.+)", line, re.I)
        if match:
            if status < int(match[1]):
                continue
            line = match[2]
        if line in ("goto MODE_VR", "goto MODE_2D", "exit /b 89"):
            return line
        raise AssertionError("unknown dispatch: " + line)
    raise AssertionError("fell through without explicit launch selection")


def probe_flags(source, mode, inherited):
    """Read actual SET statements before the game start in the chosen mode."""
    block = source.split(":" + mode + "\n", 1)[1]
    block = block.split('start "" "%~dp0OR2006C2C.exe"', 1)[0]
    flags = dict(inherited)
    for key, value in re.findall(
        r'^set "(OUTRUN_VR_EXTERNAL_(?:FIXED_FUNCTION|PBR_STEREO)_TEST)=([01])"$',
        block, re.M):
        flags[key] = int(value)
    return (flags["OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST"],
            flags["OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST"])


def physical_vr_policy(source, inherited_scale, saved_debug, saved_stereo):
    """Evaluate actual VR SET/CLI ordering for hidden prewarm and DLL fallback."""
    vr = source.split(":MODE_VR\n", 1)[1].split("\n:CHECK_HOST", 1)[0]
    prewarm = vr.index("Start-Process -FilePath $env:OUTRUN_VR_HOST")
    start = vr.index('start "" "%~dp0OR2006C2C.exe"')
    assert prewarm < start
    def scale_at(offset):
        matches = re.findall(r'^set "OUTRUN_VR_RENDER_SCALE=([^"]+)"$',
                             vr[:offset], re.M)
        return matches[-1] if matches else inherited_scale
    settings = {"HmdlessDebugMode": saved_debug, "Stereo": saved_stereo}
    for name, value in re.findall(r'-VR\.(HmdlessDebugMode|Stereo)=([^\s^]+)',
                                  vr[start:]):
        settings[name] = value
    return (scale_at(prewarm), scale_at(start),
            settings["HmdlessDebugMode"], settings["Stereo"])


def host_guard(source):
    return source.split("\n:CHECK_HOST\n", 1)[1]


def simulate_host_scan(source, rows, tasklist_status):
    """Model the actual guard's CSV first field and success marker."""
    guard = host_guard(source)
    assert 'set "EXT16_HOST_SCAN_OK="' in guard
    assert 'set "EXT16_HOST_FOUND="' in guard
    assert 'set "EXT16_GAME_FOUND="' in guard
    assert 'tasklist /FO CSV /NH' in guard
    assert 'if /I "%%~P"=="OR2006C2C.exe" set "EXT16_GAME_FOUND=1"' in guard
    assert 'if defined EXT16_GAME_FOUND (' in guard
    assert '^&^& echo EXT16_TASKLIST_OK' in guard
    assert 'if not defined EXT16_HOST_SCAN_OK (' in guard
    assert 'if defined EXT16_HOST_FOUND (' in guard
    output = list(rows)
    if tasklist_status == 0:
        output.append("EXT16_TASKLIST_OK")
    fields = [row.split(",", 1)[0].strip('"') for row in output]
    if "EXT16_TASKLIST_OK" not in fields:
        return 89
    if any(field.lower() in ("outrun-vr-host.exe", "or2006c2c.exe")
           for field in fields):
        return 88
    return 0


HOST_SCAN_CASES = (
    ((), 0, 0),
    (("INFO: No tasks match the specified criteria.",), 0, 0),
    (('"outrun-vr-host.exe","1234","Console","1","1 K"',), 0, 88),
    (('"OUTRUN-VR-HOST.EXE","4321"',), 0, 88),
    (('"OR2006C2C.exe","1111","Console","1","1 K"',), 0, 88),
    (('"or2006c2c.EXE","2222"',), 0, 88),
    (('"OR2006C2C.exe","1111"', '"outrun-vr-host.exe","2222"'), 0, 88),
    (('"OR2006C2C.exe","1111"',), 1, 89),
    (('"explorer.exe","1111"', '"OR2006C2C-backup.exe","2222"'), 0, 0),
    ((), 1, 89),
    (("ERROR: Access denied.",), 1, 89),
    (('"outrun-vr-host.exe","1234"',), 1, 89),
    ((), 9009, 89),
)


class LauncherIsolationTest(unittest.TestCase):
    def test_host_scan_routes_and_negative(self):
        for name in LAUNCHERS:
            source = (ROOT / name).read_text(encoding="utf-8")
            for rows, code, expected in HOST_SCAN_CASES:
                with self.subTest(launcher=name, rows=rows, code=code):
                    self.assertEqual(simulate_host_scan(source, rows, code), expected)
            # Old pipe tested FIND only; empty/failed TASKLIST allowed launch.
            self.assertEqual(simulate_host_scan(source, (), 1), 89)
            self.assertFalse(is_isolated_launcher(source.replace(
                "^&^& echo EXT16_TASKLIST_OK", "^& echo EXT16_TASKLIST_OK")))
            self.assertFalse(is_isolated_launcher(source.replace(
                "if errorlevel 89 exit /b 89", "rem ignore scan failure")))

    def test_game_without_host_regression(self):
        for name in LAUNCHERS:
            source = (ROOT / name).read_text(encoding="utf-8")
            game_only = ('"OR2006C2C.exe","1111"',)
            self.assertEqual(simulate_host_scan(source, game_only, 0), 88)
            # Old TASKLIST filter would remove the only game row before
            # the guard saw it; its empty successful scan admitted launch.
            old_filtered = tuple(row for row in game_only
                                 if row.split(",", 1)[0].strip('"').lower()
                                 == "outrun-vr-host.exe")
            self.assertEqual(simulate_host_scan(source, old_filtered, 0), 0)
            self.assertFalse(is_isolated_launcher(source.replace(
                "tasklist /FO CSV /NH",
                'tasklist /FI "IMAGENAME eq outrun-vr-host.exe" /FO CSV /NH')))
            self.assertFalse(is_isolated_launcher(source.replace(
                'set "EXT16_GAME_FOUND="', "rem missing game flag reset")))
            self.assertFalse(is_isolated_launcher(source.replace(
                'if defined EXT16_GAME_FOUND (', "if defined UNKNOWN_FLAG (")))

    @unittest.skipUnless(os.name == "nt", "actual CMD guard requires Windows")
    def test_native_cmd_host_scan(self):
        # Replace only TASKLIST with a deterministic fixture. The FOR /F,
        # escaping, marker, variable reset and subroutine are real CMD code.
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            stub = root / "scan-stub.cmd"
            fixture = root / "host-guard.cmd"
            for name in LAUNCHERS:
                source = (ROOT / name).read_text(encoding="utf-8")
                guard = host_guard(source)
                command = 'tasklist /FO CSV /NH'
                self.assertEqual(guard.count(command), 1)
                guard = guard.replace(command, "call scan-stub.cmd")
                fixture.write_text(
                    '@echo off\nsetlocal\nset "EXT16_HOST_SCAN_OK=1"\n'
                    'set "EXT16_HOST_FOUND=1"\nset "EXT16_GAME_FOUND=1"\n'
                    'call :CHECK_HOST\n'
                    'if errorlevel 89 exit /b 89\nif errorlevel 88 exit /b 88\n'
                    'if errorlevel 1 exit /b 89\nexit /b 0\n:CHECK_HOST\n'
                    + guard, encoding="ascii")
                for rows, code, expected in HOST_SCAN_CASES:
                    stub.write_text("@echo off\n" +
                        "".join("echo " + row + "\n" for row in rows) +
                        "exit /b " + str(code) + "\n", encoding="ascii")
                    with self.subTest(launcher=name, rows=rows, code=code):
                        result = subprocess.run(
                            ["cmd.exe", "/d", "/c", fixture.name], cwd=root,
                            capture_output=True, timeout=10)
                        self.assertEqual(result.returncode, expected)

    def test_choice_routes_and_negative(self):
        for name in LAUNCHERS:
            source = (ROOT / name).read_text(encoding="utf-8")
            for code, expected in ((1, "goto MODE_2D"), (2, "goto MODE_VR"),
                                   (0, "exit /b 89"), (3, "exit /b 89"),
                                   (255, "exit /b 89"), (9009, "exit /b 89")):
                with self.subTest(launcher=name, code=code):
                    self.assertEqual(simulate_choice(source, code), expected)
            old = source.replace("if errorlevel 3 exit /b 89\n", "").replace(
                "if errorlevel 1 goto MODE_2D\nexit /b 89", "goto MODE_2D")
            self.assertEqual(simulate_choice(old, 0), "goto MODE_2D")
            self.assertEqual(simulate_choice(old, 255), "goto MODE_VR")

    @unittest.skipUnless(os.name == "nt", "actual CMD dispatch requires Windows")
    def test_native_cmd_choice_dispatch(self):
        # Execute the real dispatch lines with injected CHOICE return codes.
        # No game/host launch, interactive prompt or test installation needed.
        with tempfile.TemporaryDirectory() as temp:
            fixture = Path(temp) / "choice.cmd"
            for name in LAUNCHERS:
                source = (ROOT / name).read_text(encoding="utf-8")
                body = "\n".join(choice_dispatch(source))
                for code, expected in ((0, 89), (1, 41), (2, 42),
                                       (3, 89), (255, 89), (9009, 89)):
                    fixture.write_text(
                        "@echo off\ncall :inject\n" + body +
                        "\n:MODE_2D\nexit /b 41\n:MODE_VR\nexit /b 42\n" +
                        ":inject\nexit /b " + str(code) + "\n",
                        encoding="ascii")
                    with self.subTest(launcher=name, code=code):
                        result = subprocess.run(
                            ["cmd.exe", "/d", "/c", str(fixture)],
                            capture_output=True, timeout=10)
                        self.assertEqual(result.returncode, expected)

    def test_probe_modes_ignore_inherited_environment(self):
        fixed = "OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST"
        pbr = "OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST"
        expected = ((1, 0), (1, 0), (0, 0), (0, 1), (0, 1), (0, 0))
        for name, vr_expected in zip(LAUNCHERS, expected):
            source = (ROOT / name).read_text(encoding="utf-8")
            for f in (0, 1):
                for p in (0, 1):
                    inherited = {fixed: f, pbr: p}
                    with self.subTest(launcher=name, inherited=inherited):
                        self.assertEqual(probe_flags(source, "MODE_2D", inherited),
                                         (0, 0))
                        self.assertEqual(probe_flags(source, "MODE_VR", inherited),
                                         vr_expected)
            # A removed explicit PBR reset must reproduce the inherited leak.
            if vr_expected[1] == 0:
                broken = source.replace('set "' + pbr + '=0"\n', "")
                self.assertNotEqual(probe_flags(broken, "MODE_VR",
                                               {fixed: 1, pbr: 1}), vr_expected)

    def test_physical_vr_launch_ignores_diagnostic_overrides(self):
        for name in LAUNCHERS:
            source = (ROOT / name).read_text(encoding="utf-8")
            for scale in ("0.5", "1.7", "1.0"):
                for debug in ("0", "2"):
                    for stereo in ("true", "false"):
                        with self.subTest(launcher=name, scale=scale,
                                          debug=debug, stereo=stereo):
                            self.assertEqual(physical_vr_policy(source, scale, debug, stereo),
                                             ("1.0", "1.0", "0", "true"))
            for marker in ('set "OUTRUN_VR_RENDER_SCALE=1.0"\n',
                           ' -VR.HmdlessDebugMode=0 ^\n', ' -VR.Stereo=true ^\n'):
                self.assertEqual(source.count(marker), 1)
                broken = source.replace(marker, "")
                self.assertNotEqual(physical_vr_policy(broken, "0.5", "2", "false"),
                                    ("1.0", "1.0", "0", "true"))
            late = source.replace('set "OUTRUN_VR_RENDER_SCALE=1.0"\n', "").replace(
                '\nstart "" "%~dp0OR2006C2C.exe" ^',
                '\nset "OUTRUN_VR_RENDER_SCALE=1.0"\nstart "" "%~dp0OR2006C2C.exe" ^')
            self.assertEqual(physical_vr_policy(late, "0.5", "2", "false"),
                             ("0.5", "1.0", "0", "true"))
            flat = source.split(":MODE_2D\n", 1)[1].split(":MODE_VR\n", 1)[0]
            self.assertIn('set "OUTRUN_VR_FORCE_DISABLED=1"', flat)
            self.assertNotIn("-VR.Stereo=true", flat)

    def test_all_real_launchers_positive(self):
        for name in LAUNCHERS:
            with self.subTest(launcher=name):
                source = (ROOT / name).read_text(encoding="utf-8")
                self.assertTrue(is_isolated_launcher(source))
                self.assertIn(EXPECTED[name], source)
                self.assertIn("-VR.PreferD3D9Ex=true", source)
                self.assertIn("-VR.DirectGpuOnly=true", source)

    def test_f50_pbr_trace_is_one_car_only(self):
        source = (ROOT / "RUN-FERRARI16-V003-PBR-TRACE.cmd").read_text(encoding="utf-8")
        vr = source.split(":MODE_VR\n", 1)[1].split("\n:CHECK_HOST", 1)[0]
        self.assertEqual(re.findall(r"-VR\.ExternalFerrariTestCarId=([^\s^]+)", vr), ["%OUTRUN_AC_KN5_TARGET%"])
        self.assertIn('set "OUTRUN_AC_KN5_TARGET=2"', source)
        self.assertIn("-VR.ExternalFerrariTest=true", vr)
        self.assertIn("-VR.F50ExternalModel=false", vr)
        self.assertIn("-VR.ExternalFerrariNativeCallbackReplacement=true", vr)
        self.assertIn("OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST=1", vr)

    def test_f50_private_inputs_before_any_vr_launch(self):
        source = (ROOT / "RUN-FERRARI16-V003-PBR-TRACE.cmd").read_text(encoding="utf-8")
        flat, vr = source.split(":MODE_VR\n", 1)
        block = vr.split("rem F50 private playable preflight:", 1)[1].split(
            'set "OUTRUN_VR_LAUNCH=1"', 1)[0]
        for name in ("dinput8.dll", "outrun-vr-host.exe",
                     r"ExternalCars\car_id_02.ovc", "F50_External_Test.ovc"):
            self.assertIn('"%~dp0' + name + '"', block)
            self.assertNotIn('if not exist "%~dp0' + name + '"', flat)
        self.assertEqual(block.count("\ncall :CHECK_KN5\n"), 1)
        self.assertEqual(block.count("exit /b 87"), 4)
        self.assertNotIn("Start-Process", block)
        self.assertLess(vr.index(block), vr.index("Start-Process"))

    @unittest.skipUnless(os.name == "nt", "actual F50 CMD preflight requires Windows")
    def test_native_f50_private_input_preflight(self):
        source = (ROOT / "RUN-FERRARI16-V003-PBR-TRACE.cmd").read_text(encoding="utf-8")
        vr = source.split(":MODE_VR\n", 1)[1]
        block = vr[vr.index('if not exist "%~dp0dinput8.dll"'):vr.index(
            'set "OUTRUN_VR_LAUNCH=1"')]
        dll, host = "dinput8.dll", "outrun-vr-host.exe"
        canonical, legacy = "ExternalCars/car_id_02.ovc", "F50_External_Test.ovc"
        for files, expected in (((), 87), ((host, canonical), 87),
                ((dll, canonical), 87), ((dll, host), 87),
                ((dll, host, canonical), 0), ((dll, host, legacy), 0)):
            with self.subTest(files=files), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                for name in files:
                    file = root / name
                    file.parent.mkdir(parents=True, exist_ok=True)
                    file.touch()
                fixture = root / "preflight.cmd"
                fixture.write_text("@echo off\n" + block + "exit /b 0\n", encoding="ascii")
                result = subprocess.run(["cmd.exe", "/d", "/c", fixture.name],
                    cwd=root, capture_output=True, timeout=10)
                self.assertEqual(result.returncode, expected)

    def test_kn5_opt_in_is_local_to_f50_vr(self):
        flag = "OUTRUN_VR_ASSETTO_KN5_TEST"
        for name in LAUNCHERS:
            source = (ROOT / name).read_text(encoding="utf-8")
            with self.subTest(launcher=name):
                self.assertIn('set "' + flag + '="', source.split(MARKER, 1)[0])
                self.assertEqual(source.count('set "' + flag + '=1"'),
                                 int(name == "RUN-FERRARI16-V003-PBR-TRACE.cmd"))
        source = (ROOT / "RUN-FERRARI16-V003-PBR-TRACE.cmd").read_text(encoding="utf-8")
        self.assertIn('if /I "%~1"=="ac-kn5" goto MODE_VR', source)
        vr = source.split(":MODE_VR\n", 1)[1].split("Start-Process", 1)[0]
        self.assertIn('if /I "%~1"=="ac-kn5" goto PREFLIGHT_KN5', vr)
        self.assertIn('\n:PREFLIGHT_KN5\ncall :CHECK_KN5\n'
                      'if errorlevel 1 goto REFUSE_KN5\n'
                      'if not errorlevel 0 goto REFUSE_KN5\n'
                      'set "' + flag + '=1"\ngoto F50_READY\n', vr)
        self.assertRegex(vr, r'\n:REFUSE_KN5\necho [^\n]+\nexit /b 87\n\n:F50_READY\n')
        self.assertIn('Set-Location -LiteralPath $env:OUTRUN_EXT16_KN5_TEST_ROOT;', source)
        self.assertIn('if defined ' + flag + ' if not defined OUTRUN_AC_KN5_MANAGER_PROFILE (\n'
                      ' set "OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST=1"\n'
                      ' set "OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST=0"\n)', vr)
        kn5_check = source.split("\n:CHECK_KN5\n", 1)[1]
        self.assertNotIn("Dashboard", kn5_check)
        self.assertNotIn(".ovc", kn5_check.lower())
        self.assertIn("analog_instruments.ini", kn5_check)
        self.assertIn("data.acd", kn5_check)
        self.assertNotIn("OpenRead", kn5_check)  # native selects and parses LOD_0
        self.assertIn(r"ExternalCars\AssettoCorsa\F50", source)

    def test_ac_manager_dispatch_uses_validated_numeric_slot(self):
        source=(ROOT/"RUN-FERRARI16-V003-PBR-TRACE.cmd").read_text(encoding="ascii")
        self.assertIn('if /I "%~1"=="ac-kn5-manager" goto MODE_KN5_MANAGER', source)
        self.assertIn("-VR.ExternalFerrariTestCarId=%OUTRUN_AC_KN5_TARGET%", source)
        self.assertNotIn("%OUTRUN_VR_ASSETTO_KN5_SLOT%", source)
        self.assertNotIn("%OUTRUN_VR_ASSETTO_KN5_CAR%", source)
        self.assertNotIn("%OUTRUN_VR_ASSETTO_KN5_SKIN%", source)
        self.assertIn('set "OUTRUN_VR_ASSETTO_KN5_SKIN="', source)
        self.assertIn('if defined OUTRUN_VR_ASSETTO_KN5_TEST if not defined OUTRUN_AC_KN5_MANAGER_PROFILE (', source)
        self.assertIn("exit (30+$slot)", source)
        self.assertIn(r"ExternalCars\AssettoCorsa\Cars", source)

    @unittest.skipUnless(os.name == "nt", "real F50 CMD and PS5.1 preflight require Windows")
    def test_native_kn5_dispatch(self):
        # Execute real profile selection, marker, path and header checks.
        # Stub only the process listing; replace both game starts and prewarm with receipts.
        source = (ROOT / "RUN-FERRARI16-V003-PBR-TRACE.cmd").read_text(encoding="ascii")
        prefix = source.split('if exist "%OUTRUN_VR_HOST%" (', 1)[0]
        prefix = prefix.replace('start "" "%~dp0OR2006C2C.exe"',
                                'echo FLAT=[%OUTRUN_VR_ASSETTO_KN5_TEST%]')
        fixture = prefix + (
            'echo VR=[%OUTRUN_VR_ASSETTO_KN5_TEST%] FF=%OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST%'
            ' PBR=%OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST% SLOT=%OUTRUN_AC_KN5_TARGET%\nexit /b 0\n:CHECK_KN5\n'
        ) + source.split('\n:CHECK_KN5\n', 1)[1]
        self.assertNotIn("Start-Process", fixture)
        self.assertNotIn('start ""', fixture)
        fixture = fixture.replace("tasklist /FO CSV /NH", "call scan-stub.cmd")
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve() / "game [isolated] & test"
            root.mkdir()
            (root/"check.cmd").write_text(fixture, encoding="ascii")
            (root/"scan-stub.cmd").write_text("@echo off\nexit /b 0\n", encoding="ascii")
            for name in ("OR2006C2C.exe", "dinput8.dll", "outrun-vr-host.exe"):
                (root/name).touch()
            def run(args, code, receipt=None, case="", selected=()):
                env={**os.environ, "OUTRUN_VR_ASSETTO_KN5_TEST":"1"}
                for key in ("OUTRUN_VR_ASSETTO_KN5_SLOT","OUTRUN_VR_ASSETTO_KN5_CAR"):
                    env.pop(key,None)
                for key,value in zip(("OUTRUN_VR_ASSETTO_KN5_SLOT","OUTRUN_VR_ASSETTO_KN5_CAR"),selected):
                    env[key]=value
                result = subprocess.run(["cmd.exe", "/d", "/v:off", "/c", "check.cmd", *args],
                    cwd=root, env=env,
                    capture_output=True, timeout=30)
                self.assertEqual(result.returncode, code, (case, args, result.stdout, result.stderr))
                if receipt:
                    self.assertIn(receipt, result.stdout, (args, result.stderr))
                else:
                    self.assertNotIn(b"VR=[", result.stdout)
                    self.assertNotIn(b"FLAT=[", result.stdout)
            ac = ["ac-kn5"]
            ok = b"VR=[1] FF=1 PBR=0"
            run(ac, 87)
            marker = root/".ferrari16-isolated.json"
            marker.write_text(json.dumps({"Schema":1, "Purpose":"FERRARI16_ISOLATED_V003_TEST_COPY",
                "SourceRoot":str(root.parent/"official"), "TestRoot":str(root)}), encoding="ascii")
            run(["vr","ac-kn5"], 87)
            run(["ac-kn5","extra"], 87)
            run(["2d"], 0, b"FLAT=[]")
            (root/"F50_External_Test.ovc").touch()
            run(["vr"], 0, b"VR=[] FF=0 PBR=1")
            run(ac, 87, case="legacy OVC only")
            base = root/"ExternalCars/AssettoCorsa/F50"
            base.mkdir(parents=True)
            car = base/"private_name.kn5"
            car.write_bytes(b"sc6969\x05\0\0\0" + bytes(24))
            run(ac, 87, case="flat KN5 cannot supply its authored settings")
            folder = base/"private_name"
            folder.mkdir()
            body = folder/car.name
            car.rename(body)
            run(ac, 87, case="missing AC analog configuration")
            data = folder/"data"
            data.mkdir()
            analog = data/"analog_instruments.ini"
            analog.touch()
            run(ac, 87, case="empty AC analog configuration")
            analog.write_text("[RPM_INDICATOR]\n", encoding="ascii")
            run(ac, 0, ok, case="car folder without any dashboard OVC")
            saved = marker.read_bytes()
            marker.write_text("{}", encoding="ascii")
            run(ac, 87, case="invalid marker with car folder")
            marker.write_bytes(saved)
            (base/"collider.kn5").touch()
            run(ac, 87, case="mixed flat files and car folder")
            (base/"collider.kn5").unlink()
            other = base/"second-car"
            other.mkdir()
            run(ac, 87, case="ambiguous original car folders")
            other.rmdir()
            body.rename(folder/"different_name.kn5")
            (data/"lods.ini").write_text("[LOD_0]\nFILE=different_name.kn5\n", encoding="ascii")
            run(ac, 0, ok, case="native worker chooses LOD_0, not shell")
            analog.write_bytes(b"x" * 65537)
            run(ac, 87, case="oversize AC analog configuration")
            acd = folder/"data.acd"
            acd.write_bytes(bytes(32))
            run(ac, 87, case="do not mask an invalid loose configuration")
            analog.unlink()
            (data/"lods.ini").unlink()
            data.rmdir()
            run(ac, 0, ok, case="standard packed data; content checked natively")
            acd.write_bytes(b"")
            run(ac, 87, case="empty pack")
            managed=root/"ExternalCars/AssettoCorsa/Cars/my_f50"
            managed.mkdir(parents=True)
            (managed/"data.acd").write_bytes(bytes(32))
            profile=["ac-kn5-manager"]
            run(profile,87,case="missing manager mapping")
            run(profile,87,case="missing manager leaf",selected=("2",))
            run(profile,0,b"VR=[1] FF=0 PBR=1 SLOT=11",case="canonical F40",selected=("11","my_f50"))
            run(profile,0,b"VR=[1] FF=0 PBR=1 SLOT=28",case="canonical F430 Spider",selected=("28","my_f50"))
            run(profile,87,case="retail alias not accepted as canonical",selected=("17","my_f50"))
            run(profile,87,case="path escape rejected",selected=("2","../my_f50"))
            run(profile,87,case="shell punctuation stays data",selected=("2","my_f50&echo"))
            run(profile,87,case="device leaf rejected",selected=("2","COM1"))

    def test_matched_all_car_gpu_trace_pair(self):
        for name, scene, enabled in (
            ("RUN-FERRARI16-V003-ALL-CARS-PBR-TRACE.cmd", "FERRARI16_PBR_ON", True),
            ("RUN-FERRARI16-V003-MODEL-OFF-TRACE.cmd", "FERRARI16_STOCK_OFF", False)):
            source=(ROOT / name).read_text(encoding="utf-8")
            flat=source.split(":MODE_2D\n",1)[1].split(":MODE_VR\n",1)[0]
            vr=source.split(":MODE_VR\n",1)[1].split("\n:CHECK_HOST",1)[0]
            self.assertIn('set "OUTRUN_VR_GPU_PROFILE=0"',flat)
            self.assertIn('set "OUTRUN_VR_GPU_PROFILE=1"',vr)
            self.assertIn('set "OUTRUN_VR_GPU_SCENE='+scene+'"',vr)
            self.assertIn("-VR.FileLogging=true",vr)
            self.assertIn("-VR.ExternalFerrariNativeCallbackReplacement="+str(enabled).lower(),vr)
            if enabled:self.assertIn("-VR.ExternalFerrariTestCarId=-1",vr)

    def test_negative_global_host_kill(self):
        source = (ROOT / LAUNCHERS[0]).read_text(encoding="utf-8")
        self.assertFalse(is_isolated_launcher(source + "\ntaskkill /IM outrun-vr-host.exe /F"))

    def test_negative_no_test_marker(self):
        source = (ROOT / LAUNCHERS[0]).read_text(encoding="utf-8")
        self.assertFalse(is_isolated_launcher(source.replace(MARKER, "rem marker removed")))

    def test_negative_no_host_conflict_guard(self):
        source = (ROOT / LAUNCHERS[0]).read_text(encoding="utf-8")
        self.assertFalse(is_isolated_launcher(source.replace(
            'call :CHECK_HOST', 'echo removed')))

if __name__ == "__main__":
    unittest.main(verbosity=2)