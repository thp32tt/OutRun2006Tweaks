"""Exercise the extracted ZIP's verified one-slot entry. No game or hardware."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
import zlib

from ferrari16_package_integrity_test import make_pe, pkg, SHA

ROOT = Path(__file__).resolve().parents[1]
CMD = 'RUN-FERRARI16-V003-ALL-CARS-PBR-TRACE.cmd'
def hashof(p): return hashlib.sha256(p.read_bytes()).hexdigest()

def synthetic_body(role='embedded', *, pairs=None, calibration=None):
    if pairs is None:
        pairs = [] if role=='body' else [(1,0),(2,0)] + [(3,g) for g in range(7)]
    names = [b'EXT_DASH_%d' % i for i in range(len(pairs))]
    if role=='body': names += [b'EXT_OPAQUE_00']
    if role!='dashboard': names += [b'EXT_GLASS_00']
    verts=b''.join(struct.pack('<8f',*v) for v in ((0,0,0,0,1,0,0,0),(1,0,0,0,1,0,1,0),(0,1,0,0,1,0,0,1)))
    meshes=b''.join(struct.pack('<HHIII',len(n),0,3,3,4)+n+verts+struct.pack('<3I',0,1,2) for n in names)
    dds=bytearray(132); dds[:4]=b'DDS '
    for o,v in {4:124,12:1,16:1,28:1,76:32,80:65,88:32,92:0xff0000,96:0xff00,100:0xff,104:0xff000000}.items():struct.pack_into('<I',dds,o,v)
    data=meshes+struct.pack('<I',len(dds))+dds+b'OVCPBR3!'+struct.pack('<3fII',.5,0,1,0,0)+b'OVCDASH4'+struct.pack('<I',len(pairs))
    for i,(k,g) in enumerate(pairs):
        sweep = (calibration or {}).get(i, (0,320,-1,1))
        data+=struct.pack('<4I10f',i,k,g,0,0,0,0,1,0,0,*sweep)
    return b'OVRCABH4'+struct.pack('<7I',4,len(names),1,3*len(names),len(names),len(data),zlib.crc32(data)&0xffffffff)+data

class VerifiedSlotTest(unittest.TestCase):
    def setUp(self):
        t=tempfile.TemporaryDirectory(); self.addCleanup(t.cleanup); base=Path(t.name).resolve()
        root=self.game=base/'game'; (root/'ExternalCars/Dashboard').mkdir(parents=True)
        dll=root/'dinput8.dll'; host=root/'outrun-vr-host.exe'
        dll.write_bytes(make_pe(0x14c)); host.write_bytes(make_pe(0x8664))
        exe=root/'OR2006C2C.exe'; exe.write_bytes(b'fixture retail')
        self.marker=root/'.ferrari16-isolated.json'
        self.marker.write_text(json.dumps(dict(Schema=1,Purpose='FERRARI16_ISOLATED_V003_TEST_COPY',
            SourceRoot=str(base/'original'),TestRoot=str(root),OriginalHashes={exe.name:hashof(exe)})),encoding='utf-8-sig')
        out=base/'pkg.zip'; self.pkg=base/'unpacked'
        pkg.build_package(ROOT,dll,host,SHA,out)
        with zipfile.ZipFile(out) as z:z.extractall(self.pkg)
        shutil.copyfile(self.pkg/'LAUNCHERS'/CMD,root/CMD)
        self.body=root/'ExternalCars/car_id_05.ovc'
        self.body.write_bytes(synthetic_body())
        self.sha=hashof(self.body)
    def check(self,*extra,slot=5,body=None):
        return subprocess.run([sys.executable,'-B',str(self.pkg/'PREFLIGHT/run_verified_car.py'),
            '--game-root',str(self.game),'--car-id',str(slot),'--body-sha256',body or self.sha,*extra],
            capture_output=True,text=True,timeout=10)
    def test_verified_one_slot_no_launch_or_mutation(self):
        (self.game/'ExternalCars/car_id_02.ovc').write_bytes(b'unrelated')
        r=self.check(); self.assertEqual(r.returncode,0,r.stderr+r.stdout)
        self.assertIn('VERIFIED_SLOT=5',r.stdout); self.assertIn('HMD_UNTESTED',r.stdout)
        self.assertEqual(hashof(self.body),self.sha); self.assertFalse(list(self.game.rglob('__pycache__')))
    def test_f50_external_gauges_require_exact_dashboard(self):
        self.body=self.game/'ExternalCars/car_id_02.ovc'
        self.body.write_bytes(synthetic_body('body'))
        self.sha=hashof(self.body)
        self.assertNotEqual(self.check(slot=2).returncode,0)
        dash=self.game/'ExternalCars/Dashboard/car_id_02.ovc'
        dash.write_bytes(synthetic_body('dashboard'))
        self.assertNotEqual(self.check(slot=2).returncode,0)
        self.assertNotEqual(self.check('--dashboard-sha256',self.sha,slot=2).returncode,0)
        r=self.check('--dashboard-sha256',hashof(dash),slot=2)
        self.assertEqual(r.returncode,0,r.stderr)
    def check_f50(self, body, overlay):
        path=self.game/'ExternalCars/car_id_02.ovc'
        dash=self.game/'ExternalCars/Dashboard/car_id_02.ovc'
        path.write_bytes(body)
        dash.write_bytes(overlay)
        return self.check('--dashboard-sha256',hashof(dash),slot=2,body=hashof(path))

    def test_gear_mesh_does_not_keep_body_visible_in_every_gear(self):
        # Only the first-gear digit is opaque. Neutral has no body meshes,
        # even when the separately installed overlay covers every gear.
        r=self.check_f50(synthetic_body(pairs=[(3,1)]),synthetic_body('dashboard'))
        self.assertNotEqual(r.returncode,0,r.stdout)
        self.assertIn('no visible opaque body for gears [0, 2, 3, 4, 5, 6]',r.stderr)
        # A permanently visible body alongside the exact same digit works.
        r=self.check_f50(synthetic_body('body',pairs=[(3,1)]),synthetic_body('dashboard'))
        self.assertEqual(r.returncode,0,r.stderr)

    def test_motionless_needles_do_not_earn_coverage(self):
        for index,sweep in [(0,(0,320,1,1)),(0,(500,550,-1,1)),
                            (1,(-500,0,-1,1)),(1,(20000,21000,-1,1)),
                            (0,(0,3e38,1,2))]:
            with self.subTest(index=index,sweep=sweep):
                r=self.check_f50(synthetic_body('body'),
                                 synthetic_body('dashboard',calibration={index:sweep}))
                self.assertNotEqual(r.returncode,0,r.stdout)
                self.assertIn('stationary dashboard needle',r.stderr)
        # Reversed direction and partial overlap with sanitized telemetry are legal.
        r=self.check_f50(synthetic_body('body'),synthetic_body('dashboard',
                         calibration={0:(490,550,2,-2),1:(19999,21000,-1,1)}))
        self.assertEqual(r.returncode,0,r.stderr)

    def test_overlay_cannot_repair_an_embedded_frozen_needle(self):
        frozen={0:(0,320,1,1)}
        r=self.check_f50(synthetic_body('body',pairs=[(1,0)],calibration=frozen),
                         synthetic_body('dashboard'))
        self.assertNotEqual(r.returncode,0,r.stdout)
        self.assertIn('stationary dashboard needle',r.stderr)
        # Conversely a suppressed, static duplicate should NOT block a good body.
        r=self.check_f50(synthetic_body('body',pairs=[(1,0)]),
                         synthetic_body('dashboard',calibration=frozen))
        self.assertEqual(r.returncode,0,r.stderr)
        # Fixed and animated submeshes can belong to the same instrument.
        r=self.check_f50(synthetic_body('body',pairs=[(1,0),(1,0)],calibration=frozen),
                         synthetic_body('dashboard'))
        self.assertEqual(r.returncode,0,r.stderr)

    def test_other_slot_neutral_first_only_but_still_requires_live_needles(self):
        pairs=[(1,0),(2,0),(3,0),(3,1)]
        self.body.write_bytes(synthetic_body(pairs=pairs))
        r=self.check(body=hashof(self.body))
        self.assertEqual(r.returncode,0,r.stderr)
        self.body.write_bytes(synthetic_body(pairs=pairs,calibration={1:(0,9000,0,0)}))
        r=self.check(body=hashof(self.body))
        self.assertNotEqual(r.returncode,0,r.stdout)
        self.assertIn('stationary dashboard needle: RPM',r.stderr)

    def test_f50_native_gate_and_corrupt_canonical_over_legacy(self):
        self.body.rename(self.game/'F50_External_Test.ovc')
        self.assertEqual(self.check(slot=2).returncode,0)
        (self.game/'ExternalCars/car_id_02.ovc').write_bytes(b'invalid')
        self.assertNotEqual(self.check(slot=2).returncode,0)
    def test_reject_wrong_hash_even_if_parseable_and_extra_or_missing_overlay(self):
        self.assertNotEqual(self.check(body='a'*64).returncode,0)
        self.assertNotEqual(self.check('--dashboard-sha256',self.sha).returncode,0)
        (self.game/'ExternalCars/Dashboard/car_id_05.ovc').write_bytes(b'unapproved')
        self.assertNotEqual(self.check().returncode,0)
    def test_reject_tampered_installed_runtime_and_current_copy_without_marker(self):
        for n in (CMD,'dinput8.dll','outrun-vr-host.exe','OR2006C2C.exe'):
            p=self.game/n; before=p.read_bytes(); p.write_bytes(before+b'x')
            self.assertNotEqual(self.check().returncode,0,n);p.write_bytes(before)
        self.marker.unlink();self.assertNotEqual(self.check().returncode,0)
    def test_entire_canonical_table_rejects_tuned_ids_and_invalid_hashed_ovc(self):
        for slot in [*range(15),28]:
            with self.subTest(slot=slot):
                target=self.game/'ExternalCars'/f'car_id_{slot:02d}.ovc'
                target.write_bytes(synthetic_body())
                r=self.check(slot=slot)
                self.assertEqual(r.returncode,0,r.stderr)
                self.assertIn(f'VERIFIED_SLOT={slot} ',r.stdout)
        for slot in [*range(15,28),29]:
            with self.subTest(tuned=slot):
                r=self.check(slot=slot)
                self.assertNotEqual(r.returncode,0)
                self.assertNotIn('VERIFIED_SLOT=',r.stdout)
        self.body.write_bytes(b'not an OVC despite correct hash')
        r=self.check(body=hashof(self.body))
        self.assertNotEqual(r.returncode,0);self.assertIn('slot input failed',r.stderr)
    def test_missing_model_invalid_id_or_strict_pbr_fail_closed(self):
        self.assertNotEqual(self.check(slot=-1).returncode,0)
        self.assertNotEqual(self.check(slot=17).returncode,0)
        self.assertNotEqual(self.check('--require-pbr-maps').returncode,0)
        self.body.unlink();self.assertNotEqual(self.check().returncode,0)

    def selector_source(self):
        return (self.game/CMD).read_text().split('rem BEGIN verified slot selector\n',1)[1].split(
            'rem END verified slot selector',1)[0]

    def test_refusal_exits_outside_cmd_for_body(self):
        source=self.selector_source()
        # Fail-closed control flow may not rely on EXIT from a nested compound FOR command.
        loop=source.split('for %%S in ',1)[1].split('\n)\n',1)[0].split('\n',1)[1]
        self.assertNotIn('exit ',loop.lower())
        self.assertEqual(source.count('\nexit /b 87\n'),1)

    @unittest.skipUnless(os.name=='nt','real CMD')
    def test_native_cmd_selector(self):
        tmp=self.game/'selector.cmd'
        tmp.write_text('@echo off\nsetlocal DisableDelayedExpansion\n'+self.selector_source()+
            'echo WOULD_LAUNCH %EXT16_SELECTION_ARG%\nexit /b 0\n',encoding='ascii')
        prefix='OUTRUN_EXT16_SLOT_'
        cases=[(f'canonical-{i}',{prefix+str(i):'1'},'one-slot',str(i)) for i in [*range(15),28]]
        cases += [
            ('noncanonical',{prefix+'17':'1'},'one-slot',None),
            ('absent',{},'one-slot',None),
            ('ambiguous',{prefix+'2':'1',prefix+'5':'1'},'one-slot',None),
            ('default-stays-all',{prefix+'5':'1'},'ordinary','-1'),
            ('legacy-only',{'OUTRUN_EXT16_REQUEST_SLOT':'5'},'one-slot',None),
            ('quoted-legacy-overrides-valid-flag',
                {'OUTRUN_EXT16_REQUEST_SLOT':'"5" (old & invalid)',prefix+'5':'1'},'one-slot',None),
            ('flag-value-is-never-interpolated',{prefix+'5':'"28" (not a slot & unusable)'},'one-slot','5'),
        ]
        for label,flags,mode,expected in cases:
            with self.subTest(case=label):
                env={k:v for k,v in os.environ.items() if not k.upper().startswith(('OUTRUN_EXT16_','EXT16_'))}
                env.update(flags)
                r=subprocess.run(['cmd.exe','/d','/v:off','/c',tmp.name,'vr',mode],cwd=self.game,
                    env=env,capture_output=True,text=True,timeout=7)
                output=(r.returncode,r.stdout.strip(),r.stderr.strip())
                wanted=(87,'','') if expected is None else (0,'WOULD_LAUNCH -VR.ExternalFerrariTestCarId='+expected,'')
                self.assertEqual(output,wanted)

if __name__=='__main__':unittest.main(verbosity=2)
