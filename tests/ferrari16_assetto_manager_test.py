"""Exercise the real manager against an isolated synthetic copy. No game launch."""
import ast
import hashlib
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
    def test_real_vr_launch_does_not_mask_start_failure(self):
        for name in (AC, STOCK):
            source = (ROOT/name).read_text(encoding='ascii')
            vr = source.split('\n:MODE_VR\n', 1)[1]
            start = vr.split('start "" "%~dp0OR2006C2C.exe"', 1)[1]
            self.assertEqual(start.split('\nexit /b 0', 1)[0].splitlines()[-2:],
                             ['if errorlevel 1 exit /b 90', 'if not errorlevel 0 exit /b 90'])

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

        self.backup = self.game/'FERRARI16_BACKUP_20261212_000000_0000_12345678'
        self.backup.mkdir()
        self.write_install_receipt()

    def write_install_receipt(self):
        def digest(name):
            return hashlib.sha256((self.game/name).read_bytes()).hexdigest()
        receipt = dict(Schema=1, Purpose='FERRARI16_ISOLATED_ROLLBACK', TestRoot=str(self.game),
            MarkerSha256=digest(self.marker.name), SourceSha='a'*40,
            PatchedDll=digest('dinput8.dll'), PatchedHost=digest('outrun-vr-host.exe'),
            Launchers={name:digest(name) for name in (PS, AC, STOCK)})
        (self.backup/'manifest.json').write_text(json.dumps(receipt), encoding='utf-8-sig')

    def run_ps(self, *args, script=PS, ok=True):
        flags = ['-STA'] if os.name == 'nt' else []
        env = dict(os.environ)
        env.update({PREFIX+'SLOT':'999', PREFIX+'CAR':'bad', PREFIX+'TEST':'1', PREFIX+'SKIN':'inherited'})
        result = subprocess.run([SHELL, '-NoProfile', '-NonInteractive', *flags,
            '-File', str(self.game/script), *args], env=env, cwd=self.base,
            capture_output=True, timeout=30)
        self.assertEqual(result.returncode == 0, ok, (args, result.stdout, result.stderr))
        return result.stdout

    def test_catalog_status_updates_actual_vehicle_count(self):
        # Real refresh and fixture directories on both platforms; use real
        # WinForms controls on Windows and a minimal control surface elsewhere.
        probe = self.game/'refresh-count.ps1'
        probe.write_text(r"""
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'MANAGE-ASSETTO-CARS.ps1') -List | Out-Null
$windows=[Environment]::OSVersion.Platform -eq 'Win32NT'
if($windows){$f=New-ManagerForm}
else{
    $cars=[pscustomobject]@{Items=[Collections.ArrayList]::new();SelectedItem=$null;SelectedIndex=-1}
    $f=[pscustomobject]@{Controls=@{Cars=$cars;Play=[pscustomobject]@{Enabled=$false};Status=[pscustomobject]@{Text=''}}}
}
try{
    foreach($expected in 2,3){
        if($expected -eq 3){
            $null=[IO.Directory]::CreateDirectory((Join-Path (Get-ManagerCatalog) 'another'))
        }
        Update-ManagerCatalog $f
        $actual=$f.Controls['Status'].Text
        if(!$actual.StartsWith(('차량 폴더 {0}개' -f $expected))){
            throw "Wrong catalog count; expected=$expected; status=[$actual]"
        }
    }
}finally{if($windows){$f.Dispose()}}
""",encoding='utf-8-sig')
        self.run_ps(script=probe.name)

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

    def test_selected_original_skin_does_not_edit_car_or_escape_to_another_car(self):
        name = '01 Rosso.2'
        self.paint = self.car/'skins'/name
        self.paint.mkdir(parents=True)
        (self.paint/'body.dds').write_bytes(b'original')
        (self.car/'skins'/'bad&name').mkdir()
        (self.other/'skins'/'Different').mkdir(parents=True)
        before = {p:p.read_bytes() for p in self.catalog.rglob('*') if p.is_file()}
        a = ('-Car', self.car.name, '-Slot', '2')
        r = json.loads(self.run_ps(*a, '-Skin', name))
        self.assertEqual((r['Skin'],r['Checked']), (name, 'FILES_ONLY'))
        self.assertEqual(json.loads(self.run_ps(*a))['Skin'], '')
        self.assertEqual(before, {p:p.read_bytes() for p in self.catalog.rglob('*') if p.is_file()})
        # Validate at launch, not just when populating the UI.
        probe = self.game/'skin-probe.ps1'
        probe.write_text(r'''
. (Join-Path $PSScriptRoot 'MANAGE-ASSETTO-CARS.ps1') -List | Out-Null
$ok=New-ManagerProcess 'Car_1-X' '2' -Skin '01 Rosso.2'
if($ok.EnvironmentVariables['OUTRUN_VR_ASSETTO_KN5_SKIN'] -cne '01 Rosso.2' -or
   $ok.Arguments -cne '/d /v:off /c .\RUN-FERRARI16-V003-PBR-TRACE.cmd ac-kn5-manager'){throw 'selection'}
foreach($p in @((New-ManagerProcess 'Car_1-X' '2'), (New-ManagerProcess -Stock))){
    if($p.EnvironmentVariables.ContainsKey('OUTRUN_VR_ASSETTO_KN5_SKIN')){throw 'stale child skin'}
}
if($env:OUTRUN_VR_ASSETTO_KN5_SKIN -cne 'inherited'){throw 'caller environment changed'}
if((@(Get-ManagerSkins 'Car_1-X') -join '|') -cne '01 Rosso.2'){throw 'unexpected skin'}
foreach($bad in '../Different','Different','01 rosso.2','bad&name','X:one','NUL.ext','.hidden','trail.'){
    $refused=$false
    try {$null=New-ManagerProcess 'Car_1-X' '2' -Skin $bad} catch {$refused=$true}
    if(!$refused){throw "unsafe/absent: $bad"}
}
'SKIN_OK'
''', encoding='ascii')
        self.assertIn(b'SKIN_OK', self.run_ps(script=probe.name))
        self.run_ps('-Stock','-Skin',name,ok=False)
        self.assertFalse(self.receipt.exists())

    def test_case_collision_is_not_selectable(self):
        root=self.car/'skins'
        (root/'Blue').mkdir(parents=True)
        if (root/'BLUE').exists():
            self.skipTest('Case-insensitive directory cannot hold ambiguous entries')
        (root/'BLUE').mkdir()
        for leaf in ('Blue','BLUE'):
            self.run_ps('-Car',self.car.name,'-Slot','2','-Skin',leaf,ok=False)

    def test_reparse_skin_and_skin_root_never_followed(self):
        outside = self.base/'outside'
        (outside/'Alias').mkdir(parents=True)
        root = self.car/'skins'
        root.mkdir()
        for link, target, name in [(root/'Alias', outside, 'Alias'), (root, outside, 'Alias')]:
            if link == root:
                root.rmdir()
            if os.name == 'nt':
                subprocess.run(['cmd.exe','/d','/c','mklink','/J', str(link), str(target)],
                               capture_output=True, check=True)
            else:
                link.symlink_to(target, target_is_directory=True)
            try:
                self.run_ps('-Car',self.car.name,'-Slot','2','-Skin',name,ok=False)
                self.run_ps('-Car',self.car.name,'-Slot','2')
            finally:
                if os.name == 'nt':
                    link.rmdir()
                else:
                    link.unlink()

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

    def test_mixed_install_must_not_report_ready(self):
        args = ('-Car', 'other', '-Slot', '28')
        # A stale backup from an earlier install must not shadow a valid one.
        old = self.game/'FERRARI16_BACKUP_000'
        old.mkdir()
        (old/'manifest.json').write_bytes(b'incomplete')
        self.run_ps(*args)
        for name in ('dinput8.dll', 'outrun-vr-host.exe', AC, STOCK, self.marker.name):
            with self.subTest(name=name):
                path = self.game/name
                original = path.read_bytes()
                try:
                    path.write_bytes(original + b' ')
                    self.run_ps(*(['-Stock'] if name == STOCK else args), ok=False)
                finally:
                    path.write_bytes(original)
        self.backup.rename(self.game/'unrelated')
        self.run_ps(*args, ok=False)
        self.assertFalse(self.receipt.exists())

    def test_all_slots_and_child_only_environment(self):
        fixture = self.game/'probe.ps1'
        fixture.write_text(r'''
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'MANAGE-ASSETTO-CARS.ps1') -List | Out-Null
function Get-FileHash { throw 'Hash cmdlet not available in this PS host' }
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
        self.write_install_receipt()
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

    @unittest.skipUnless(os.name == 'nt', 'WinForms, CMD and .NET Framework require Windows')
    def test_windows_click_through_real_launchers(self):
        # No game, headset or assets. Only the final EXEs are inert probes: the
        # WinForms click handlers, preflight, tasklist and both CMDs are real.
        csc = Path(os.environ['SystemRoot'])/'Microsoft.NET/Framework/v4.0.30319/csc.exe'
        probe = self.base/'receipt.cs'
        probe.write_text(r'''
using System;
using System.Collections.Generic;
using System.IO;
class Receipt {
    static void Main(string[] args) {
        if (args.Length == 0) return;  // Optional host prewarm, no hardware.
        var lines = new List<string>(args);
        foreach (var name in new[] {"LAUNCH", "ASSETTO_KN5_CAR", "ASSETTO_KN5_SLOT",
                "ASSETTO_KN5_TEST", "ASSETTO_KN5_SKIN", "EXTERNAL_FIXED_FUNCTION_TEST", "EXTERNAL_PBR_STEREO_TEST"})
            lines.Add(name + "=" + Environment.GetEnvironmentVariable("OUTRUN_VR_" + name));
        File.WriteAllLines("receipt.partial", lines);
        File.Move("receipt.partial", "receipt.txt");
    }
}
''',encoding='ascii')
        (self.other/'skins'/'Blue.92').mkdir(parents=True)
        (self.car/'skins'/'Blue.92').mkdir(parents=True)
        exe = self.game/'OR2006C2C.exe'
        subprocess.run([str(csc), '/nologo', '/target:winexe', '/out:'+str(exe), str(probe)],
                       cwd=self.base, timeout=30, check=True)
        shutil.copyfile(exe, self.game/'outrun-vr-host.exe')
        for name in (AC, STOCK):
            shutil.copyfile(ROOT/name, self.game/name)
        self.write_install_receipt()
        script = self.game/'click.ps1'
        script.write_text(r'''
param([string]$Button, [int]$Index)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'MANAGE-ASSETTO-CARS.ps1') -List | Out-Null
$f=New-ManagerForm
try {
    $f.Opacity=0
    $f.ShowInTaskbar=$false
    $f.Show()
    $skins=$f.Controls['Skins']
    if($null -eq $skins -or $skins.Items.Count -ne 2 -or $skins.SelectedIndex -ne 0){throw 'skin UI'}
    $skins.SelectedIndex=1
    $f.Controls['Cars'].SelectedItem='other'
    if($skins.SelectedIndex -ne 0 -or $skins.Items.Count -ne 2){throw 'skin from previous car'}
    $skins.SelectedItem='Blue.92'
    $f.Controls['Slots'].SelectedIndex=$Index
    $f.Controls[$Button].PerformClick()
    $path=Join-Path $PSScriptRoot 'receipt.txt'
    for($i=0; $i -lt 100 -and !(Test-Path -LiteralPath $path); $i++){Start-Sleep -Milliseconds 50}
    if(!(Test-Path -LiteralPath $path)){throw $f.Controls['Status'].Text}
    Wait-Process -Name OR2006C2C,outrun-vr-host -Timeout 5 -ErrorAction SilentlyContinue
} finally {$f.Dispose()}
''',encoding='ascii')
        for button, index, slot in [('Play', 0, '0'), ('Play', 15, '28'), ('Stock', 2, '')]:
            with self.subTest(button=button, slot=slot):
                self.run_ps(button, str(index), script=script.name)
                lines = self.receipt.read_text(encoding='utf-8-sig').splitlines()
                self.receipt.unlink()
                enabled = 'true' if slot else 'false'
                for value in ('LAUNCH=1', '-VR.Enabled=true', '-VR.Stereo=true',
                              '-VR.ExternalFerrariTest='+enabled,
                              '-VR.ExternalFerrariNativeCallbackReplacement='+enabled,
                              'ASSETTO_KN5_CAR=' + ('other' if slot else ''),
                              'ASSETTO_KN5_SKIN='+('Blue.92' if slot else ''),
                              'ASSETTO_KN5_SLOT='+slot, 'ASSETTO_KN5_TEST='+('1' if slot else ''),
                              'EXTERNAL_FIXED_FUNCTION_TEST=0',
                              'EXTERNAL_PBR_STEREO_TEST='+('1' if slot else '0')):
                    self.assertIn(value, lines)
                actual = [arg for arg in lines if arg.startswith('-VR.ExternalFerrariTestCarId=')]
                self.assertEqual(actual, ['-VR.ExternalFerrariTestCarId='+slot] if slot else [])


if __name__ == '__main__':
    unittest.main(verbosity=2)
