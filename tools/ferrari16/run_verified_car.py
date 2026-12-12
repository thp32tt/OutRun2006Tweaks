"""Verify an isolated single-car test; launch only with an explicit --launch."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys

sys.dont_write_bytecode = True
from verify_all_car_ovc import CARS, audit, render_input_issues, select_model

LAUNCHER = 'RUN-FERRARI16-V003-ALL-CARS-PBR-TRACE.cmd'
IDS = tuple(i for i, _ in CARS)


def regular(path):
    """Only read the actual selected file in a non-redirected isolated tree."""
    for part in [path, *path.parents]:
        s = part.lstat()
        if stat.S_ISLNK(s.st_mode) or getattr(s, 'st_file_attributes', 0) & 0x400:
            raise ValueError(f'redirected test path: {part}')
    if not path.is_file():
        raise ValueError(f'expected regular file: {path}')
    return path


def checked(path, expected):
    if not isinstance(expected, str) or not re.fullmatch(r'[0-9a-fA-F]{64}', expected):
        raise ValueError(f'missing or invalid expected SHA256: {path.name}')
    h = hashlib.sha256()
    with regular(path).open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    if h.hexdigest() != expected.lower():
        raise ValueError(f'SHA256 mismatch: {path.name}')


def read_json(path):
    return json.loads(regular(path).read_text(encoding='utf-8-sig'))


def verify(game, package, slot, body_sha, dash_sha, strict):
    marker = read_json(game/'.ferrari16-isolated.json')
    if (marker['Schema'] != 1 or marker['Purpose'] != 'FERRARI16_ISOLATED_V003_TEST_COPY'
        or Path(marker['TestRoot']) != game or not marker['SourceRoot']
        or Path(marker['SourceRoot']).resolve() == game):
        raise ValueError('not the prepared isolated game copy')
    checked(game/'OR2006C2C.exe', marker['OriginalHashes']['OR2006C2C.exe'])
    qa = read_json(package/'QA.json')
    if (qa['Schema'] != 1 or qa['TaskId'] != 'EXT16-005' or
        qa['PackageType'] != 'FERRARI16_ISOLATED_STATIC_TEST_ONLY' or
        qa['RuntimeValidation'] != 'UNTESTED' or qa['Quest3HardwarePass'] is not False
        or qa['Real16ModelAssetsValidated'] is not False or qa['ThirdPartyModelsBundled'] is not False
        or not re.fullmatch('[a-f0-9]{40}', qa['BuildSourceSha'])):
        raise ValueError('not an exact-SHA isolated test package')
    hashes = qa['ContentSha256']
    for name in ('dinput8.dll', 'outrun-vr-host.exe'):
        checked(game/name, hashes['PAYLOAD/'+name])
    checked(game/LAUNCHER, hashes['LAUNCHERS/'+LAUNCHER])
    for name in ('run_verified_car.py', 'verify_all_car_ovc.py', 'pbr_material_gate.py'):
        checked(package/'PREFLIGHT'/name, hashes['PREFLIGHT/'+name])

    body = select_model(game, slot)
    overlay = game/'ExternalCars'/'Dashboard'/f'car_id_{slot:02d}.ovc'
    checked(body, body_sha)
    if dash_sha is not None:
        checked(overlay, dash_sha)
    elif os.path.lexists(overlay):
        raise ValueError('installed dashboard requires its trusted --dashboard-sha256')
    # F50 admits the same strict native-gauge conditions as the existing F50 verifier.
    # Other slots: OVC structure, the original hook's tagged glass/opaque contract
    # and dashboard coverage for neutral/first. Higher gears still checked live.
    row, = audit(game, require_pbr_maps=strict, only_car=slot,
                 require_native_f50_playable=(slot == 2))
    if row['id'] != slot or row['status'] != 'PASS':
        raise ValueError('slot input failed: ' + row['body'].get('reason',row['status']))
    if (not row['body']['opaque_triangles'] or not row['body']['glass_triangles']
        or not {1,2}.issubset(row['dashboard_needle_coverage'])
        or not {0,1}.issubset(row['dashboard_gear_coverage'])):
        raise ValueError('native input lacks opaque/tagged glass, both needles, or neutral/first gear')
    if slot != 2:
        issues = render_input_issues(row, range(2))
        if issues:
            raise ValueError('slot input failed: ' + '; '.join(issues))
    if select_model(game, slot) != body:
        raise ValueError('selected body changed during preflight')
    checked(body, body_sha)
    if dash_sha is not None:
        checked(overlay, dash_sha)
    elif os.path.lexists(overlay):
        raise ValueError('dashboard changed during preflight')
    return qa['BuildSourceSha']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-root', type=Path, required=True)
    parser.add_argument('--car-id', type=int, choices=IDS, required=True)
    parser.add_argument('--body-sha256', required=True, help='from your accepted private asset manifest')
    parser.add_argument('--dashboard-sha256', help='required for any installed overlay')
    parser.add_argument('--require-pbr-maps', action='store_true')
    parser.add_argument('--launch', action='store_true', help='start the isolated VR test on Windows')
    a = parser.parse_args()
    game = a.game_root.absolute()
    try:
        sha = verify(game, Path(__file__).resolve().parent.parent, a.car_id,
                     a.body_sha256, a.dashboard_sha256, a.require_pbr_maps)
        print(f'VERIFIED_SLOT={a.car_id} SOURCE={sha} STATIC_INPUT_ONLY HMD_UNTESTED', flush=True)
        if a.launch:
            if os.name != 'nt':
                raise ValueError('--launch needs Windows; verification alone is available here')
            cmd = Path(os.environ['SystemRoot'])/'System32'/'cmd.exe'
            if not cmd.is_absolute() or not cmd.is_file():
                raise ValueError('Windows command interpreter unavailable')
            # Only fixed command literals enter cmd; paths stay in cwd, slot from canonical choices.
            env = {k:v for k,v in os.environ.items()
                   if k.upper() != 'OUTRUN_EXT16_REQUEST_SLOT' and not k.upper().startswith('OUTRUN_EXT16_SLOT_')}
            env[f'OUTRUN_EXT16_SLOT_{a.car_id}'] = '1'
            return subprocess.run([str(cmd), '/d', '/v:off', '/c', LAUNCHER, 'vr', 'one-slot'],
                                  cwd=game, env=env).returncode
    except (OSError, KeyError, TypeError, ValueError) as e:
        print(f'VERIFIED_SLOT_REFUSED: {e}', file=sys.stderr)
        return 2
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
