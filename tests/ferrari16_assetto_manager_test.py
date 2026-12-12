"""Exercise the real manager against an isolated synthetic copy. No game launch."""
import ast
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1] / 'tools/ferrari16'
PS = 'MANAGE-ASSETTO-CARS.ps1'
WRAPPER = 'OPEN-ASSETTO-MANAGER.cmd'
AC = 'RUN-FERRARI16-V003-PBR-TRACE.cmd'
STOCK = 'RUN-FERRARI16-V003-MODEL-OFF.cmd'
PREFIX = 'OUTRUN_VR_ASSETTO_KN5_'
SHELL = shutil.which('powershell.exe' if os.name == 'nt' else 'pwsh')
CARS = next(ast.literal_eval(t.value) for t in
            ast.parse((ROOT/'verify_all_car_ovc.py').read_text(encoding='utf-8')).body
            if isinstance(t, ast.Assign) and t.targets[0].id == 'CARS')


class ManagerFiles(unittest.TestCase):
    def test_fixed_wrapper(self):
        self.assertTrue((ROOT/PS).read_bytes().startswith(b'\xef\xbb\xbf'), 'PS5.1 Korean source requires BOM')
        wrapper = (ROOT/WRAPPER).read_text(encoding='ascii').lower()
        self.assertIn('-noprofile -sta -file "%~dp0' + PS.lower() + '"', wrapper)
        for word in ('-executionpolicy', 'set-executionpolicy', '%*', '%1'):
            self.assertNotIn(word, wrapper)
        if os.name == 'nt':
            self.assertTrue(SHELL)


@unittest.skipUnless(SHELL, 'PowerShell not installed; required on Windows package CI')
class ManagerSelection(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name).resolve()
        self.game = self.base/'Game & [copy] !'
        self.catalog = self.game/'ExternalCars/AssettoCorsa/Cars'
        self.catalog.mkdir(parents=True)
        shutil.copyfile(ROOT/PS, self.game/PS)
        self.marker = self.game/'.ferrari16-isolated.json'
        self.marker.write_text(json.dumps(dict(Schema=1, Purpose='FERRARI16_ISOLATED_V003_TEST_COPY',
            SourceRoot=str(self.base/'release'), TestRoot=str(self.game))), encoding='utf-8-sig')
        for name in ('OR2006C2C.exe', 'dinput8.dll', 'outrun-vr-host.exe'):
            (self.game/name).write_bytes(b'fixture')
        for name in (AC, STOCK):
            (self.game/name).write_text('@echo off\necho ' + name + ':%~1:%' + PREFIX +
                'CAR%:%' + PREFIX + 'SLOT%:%' + PREFIX + 'TEST%>receipt.txt\nexit /b 0\n',
                encoding='ascii')
        self.car = self.catalog/'Car_1-X'
        (self.car/'data').mkdir(parents=True)
        (self.car/'data/analog_instruments.ini').write_bytes(b'fixture')
        (self.car/'LOD_A.kn5').write_bytes(b'fixture')
        self.other = self.catalog/'other'
        self.other.mkdir()
        (self.other/'other.kn5').write_bytes(b'fixture')
        (self.other/'data.acd').write_bytes(b'fixture')
        self.receipt = self.game/'receipt.txt'

    def run_ps(self, *args, script=PS, ok=True):
        flags = ['-STA'] if os.name == 'nt' else []
        env = dict(os.environ)
        env.update({PREFIX+'SLOT':'999', PREFIX+'CAR':'bad', PREFIX+'TEST':'1'})
        result = subprocess.run([SHELL, '-NoProfile', '-NonInteractive', *flags,
            '-File', str(self.game/script), *args], env=env, cwd=self.base,
            capture_output=True, timeout=30)
        self.assertEqual(result.returncode == 0, ok, (args, result.stdout, result.stderr))
        return result.stdout

    def test_list_and_read_only_selection(self):
        for name in ('bad name', 'foo&bar', 'x'*97, 'collider'):
            (self.catalog/name).mkdir()
        before = {p:p.read_bytes() for p in self.game.rglob('*') if p.is_file()}
        data = json.loads(self.run_ps('-List'))
        self.assertEqual(data['Cars'], ['Car_1-X', 'other'])
        self.assertEqual([(int(x['Id']), x['Name']) for x in data['Slots']], list(CARS))
        for name, slot in [('Car_1-X', '0'), ('other', '28')]:
            r = json.loads(self.run_ps('-Car', name, '-Slot', slot))
            self.assertEqual((r['Car'], str(r['Slot'])), (name, slot))
        self.assertFalse(self.receipt.exists())
        self.assertEqual(before, {p:p.read_bytes() for p in self.game.rglob('*') if p.is_file()})

    def test_refuse_malformed_or_alias_without_launch(self):
        for car, slot in [('Car_1-X', '17'), ('Car_1-X', '02'), ('Car_1-X','2&echo'),
                          ('Car_1-X','15'), ('..','2'), ('bad&echo','0'),
                          ('other/../Car_1-X', '1'), ('missing','28')]:
            with self.subTest(car=car, slot=slot):
                self.run_ps('-Car', car, '-Slot', slot, ok=False)
        self.assertFalse(self.receipt.exists())

    def test_loose_takes_precedence_and_missing_body_is_not_stock(self):
        a = ['-Car','other','-Slot','2']
        (self.other/'data').mkdir()
        self.run_ps(*a, ok=False)
        (self.other/'data').rmdir()
        (self.other/'other.kn5').rename(self.other/'collider.kn5')
        self.run_ps(*a, ok=False)
        self.catalog.rename(self.game/'external-backup')
        self.assertEqual(json.loads(self.run_ps('-List'))['Cars'], [])
        self.run_ps('-Stock')
        self.assertFalse(self.receipt.exists())
        self.assertFalse(self.catalog.exists())

    def test_copy_marker_and_link_guards(self):
        backup = self.catalog.rename(self.catalog.with_name('outside'))
        if os.name == 'nt':
            subprocess.run(['cmd.exe','/d','/c','mklink','/J','Cars','outside'],
                           cwd=self.catalog.parent, capture_output=True, check=True)
        else:
            self.catalog.symlink_to(backup, target_is_directory=True)
        try:
            self.run_ps('-List', ok=False)
            self.run_ps('-Car','other','-Slot','2',ok=False)
        finally:
            if os.name == 'nt':
                self.catalog.rmdir()
            else:
                self.catalog.unlink()
        self.marker.write_text('{}')
        self.run_ps('-Stock',ok=False)
        self.marker.unlink()
        self.run_ps('-List',ok=False)
        self.assertFalse(self.receipt.exists())

    def test_all_slots_and_child_only_environment(self):
        fixture = self.game/'probe.ps1'
        fixture.write_text(r'''
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'MANAGE-ASSETTO-CARS.ps1') -List | Out-Null
foreach($s in $ManagerSlots) {
    $pi=New-ManagerProcess 'Car_1-X' ([string]$s.Id)
    if($pi.Arguments -cne '/d /v:off /c .\RUN-FERRARI16-V003-PBR-TRACE.cmd ac-kn5-manager' -or
       $pi.WorkingDirectory -ne $PSScriptRoot -or $pi.UseShellExecute -or
       $pi.EnvironmentVariables['OUTRUN_VR_ASSETTO_KN5_SLOT'] -cne [string]$s.Id -or
       $pi.EnvironmentVariables['OUTRUN_VR_ASSETTO_KN5_CAR'] -cne 'Car_1-X' -or
       $pi.EnvironmentVariables.ContainsKey('OUTRUN_VR_ASSETTO_KN5_TEST')){throw 'bad AC child'}
}
$pi=New-ManagerProcess -Stock
if($pi.Arguments -cne '/d /v:off /c .\RUN-FERRARI16-V003-MODEL-OFF.cmd vr' -or
   @($pi.EnvironmentVariables.Keys | Where-Object {$_ -like 'OUTRUN_VR_ASSETTO_KN5_*'}).Count){throw 'bad stock child'}
if($env:OUTRUN_VR_ASSETTO_KN5_SLOT -ne '999' -or $env:OUTRUN_VR_ASSETTO_KN5_CAR -ne 'bad' -or
   $env:OUTRUN_VR_ASSETTO_KN5_TEST -ne '1'){throw 'caller environment changed'}
'ALL_SLOTS_PASS'
''', encoding='ascii')
        self.assertIn(b'ALL_SLOTS_PASS', self.run_ps(script=fixture.name))

    @unittest.skipUnless(os.name == 'nt', 'WinForms and CMD require Windows')
    def test_windows_real_child_and_hidden_form(self):
        self.run_ps('-Car','other','-Slot','28','-Launch')
        self.assertEqual(self.receipt.read_text().strip(), AC + ':ac-kn5-manager:other:28:')
        self.run_ps('-Stock','-Launch')
        self.assertEqual(self.receipt.read_text().strip(), STOCK + ':vr:::')
        self.receipt.unlink()
        (self.game/AC).write_text('@exit /b 87\n')
        self.run_ps('-Car','other','-Slot','0','-Launch', ok=False)
        (self.catalog/'aaa_incomplete').mkdir()
        probe = self.game/'show.ps1'
        probe.write_text(r'''
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'MANAGE-ASSETTO-CARS.ps1') -List | Out-Null
$f=New-ManagerForm
try {
    if($f.Controls['Cars'].Items.Count -ne 3 -or $f.Controls['Slots'].Items.Count -ne 16){throw 'bad UI'}
    if($f.Controls['Slots'].SelectedIndex -ne 2){throw 'default must be F50'}
    if($f.Controls['Cars'].SelectedItem -cne 'Car_1-X'){throw 'bad default model'}
    'FORM_PASS'
} finally {$f.Dispose()}
''',encoding='ascii')
        self.assertIn(b'FORM_PASS', self.run_ps(script=probe.name))
        self.assertFalse(self.receipt.exists())


if __name__ == '__main__':
    unittest.main(verbosity=2)
