#!/usr/bin/env python3
"""Fail-closed, source-pinned Ferrari16 test-copy package. No game/vehicle assets."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import zipfile

from pe_image_contract import assert_pe_image

LAUNCHERS = (
    "RUN-FERRARI16-V003-ALL-CARS.cmd",
    "RUN-FERRARI16-V003-ALL-CARS-TRACE.cmd",
    "RUN-FERRARI16-V003-MODEL-OFF.cmd",
    "RUN-FERRARI16-V003-PBR-TRACE.cmd",
    "RUN-FERRARI16-V003-ALL-CARS-PBR-TRACE.cmd",
    "RUN-FERRARI16-V003-MODEL-OFF-TRACE.cmd",
)
SCRIPTS = (
    "PREPARE-FERRARI16-ISOLATED.ps1",
    "INSTALL-FERRARI16-ISOLATED.ps1",
    "RESTORE-FERRARI16-ISOLATED.ps1",
    "COLLECT-FERRARI16-LOGS.ps1",
)
LICENSES = ("COPYING.GPL3", "THIRD_PARTY_NOTICES.md")
SOURCE_SHA_RE = re.compile(r"[a-f0-9]{40}\Z")
PAYLOAD = ("PAYLOAD/dinput8.dll", "PAYLOAD/outrun-vr-host.exe")
PREFLIGHT = ("verify_all_car_ovc.py", "pbr_material_gate.py", "run_verified_car.py")
STATIC_FILES = (tuple(f"LAUNCHERS/{name}" for name in LAUNCHERS) + SCRIPTS + LICENSES
                + tuple(f"PREFLIGHT/{name}" for name in PREFLIGHT))
README = r"""Ferrari16 EXT16-005 - ISOLATED TEST COPY ONLY
DO NOT place this ZIP directly into the working v0.03 release.
Contains a same-source Windows x86 game DLL and x64 OpenXR host, no game EXE,
no original PMT and no third-party KN5/GLB/OVC/DDS models.

[AC-KN5 / F50 전용 실험판] Windows PowerShell 5.1
원본 v0.03 폴더에는 설치하지 마세요. 게임과 VR 호스트를 종료하고 이 ZIP을 별도 폴더에 풉니다.
압축 푼 폴더에서 아래 예시 경로를 바꿔 실행하세요. D:\OR-AC는 아직 없는 경로여야 합니다.
  .\PREPARE-FERRARI16-ISOLATED.ps1 -SourceRoot 'D:\OR-v003' -TestRoot 'D:\OR-AC'
  .\INSTALL-FERRARI16-ISOLATED.ps1 -GameRoot 'D:\OR-AC'
위 검증이 모두 성공한 경우에만 설치하세요. 백업 경로는 보관하세요.
  .\INSTALL-FERRARI16-ISOLATED.ps1 -GameRoot 'D:\OR-AC' -Install

테스트 사본에 사용 권한이 있는 로컬 파일을 직접 넣으세요. 두 가지가 모두 필요합니다.
  1) 차체: 아래 두 방식 중 하나만 선택합니다. 원본은 수정하거나 변환하지 않습니다.
     A. 차량 폴더 하나를 통째로 복사. 폴더명과 주 KN5 파일명이 같아야 합니다.
        예: D:\OR-AC\ExternalCars\AssettoCorsa\F50\my_f50\my_f50.kn5
     B. 파일명이 다르면 차체 KN5 하나만 F50 바로 아래에 복사. 하위 폴더 없이 사용합니다.
        예: D:\OR-AC\ExternalCars\AssettoCorsa\F50\my_car.kn5
  2) 계기판: 기존 F50 테스트용 호환 오버레이가 반드시 필요합니다. 차체 OVC는 필요 없습니다.
        D:\OR-AC\ExternalCars\Dashboard\car_id_02.ovc

테스트 사본에서 아래 명령을 실행하고 게임에서 F50을 선택하세요.
  Set-Location -LiteralPath 'D:\OR-AC'
  .\RUN-FERRARI16-V003-PBR-TRACE.cmd ac-kn5
'vr'을 붙이거나 더블클릭하면 KN5 모드가 아닙니다. 일반 비교는 RUN-FERRARI16-V003-MODEL-OFF.cmd vr.
실행 전 검사는 경로, 헤더, 계기판 파일 유무만 확인합니다. 실패 시 임의로 암호를 풀거나 검사 조건을 변경하지 마세요.
암호화되지 않은 v5/v6 정적 차체 + 내장 DDS용입니다. CSP, 스킨 교체, 애니메이션, AC 물리·사운드는 지원하지 않습니다.
유리 분류, 계기판 바인딩, 용량 등 런타임 검사에서 거부되면 순정차로 돌아갈 수 있습니다. 로그에서 FALLBACK을 확인하세요.
테스트 종료 후 복구: 압축을 푼 폴더에서 아래 5번을 실행합니다. 직접 넣은 차량 파일은 별도 보관하세요.

[Ordinary OVC route, not the ac-kn5 command]
1. Run PREPARE-FERRARI16-ISOLATED.ps1 -SourceRoot <working v0.03 path> -TestRoot <new empty path>.
2. From extracted package: INSTALL-FERRARI16-ISOLATED.ps1 -GameRoot <test path> (verify only).
3. After verifying QA.json SHA256 hashes, re-run with -Install.
4. Launch from the isolated game folder using RUN-FERRARI16-V003-MODEL-OFF.cmd,
   then RUN-FERRARI16-V003-PBR-TRACE.cmd (F50 ONLY; select F50 in game).
   Privately supply ExternalCars/car_id_02.ovc or keep your existing
   F50_External_Test.ovc at game root (only used if canonical is missing).
   Also supply ExternalCars/Dashboard/car_id_02.ovc if required.
   Use a body with opaque geometry and tagged glass, plus speed/RPM and gear
   bindings 0-6 across the body and optional dashboard. ID 17 uses the same files.
   Before launching, run from the extracted package (Python 3.10+):
   py -3 PREFLIGHT/verify_all_car_ovc.py --game-root "<test path>" --car-id 2 --require-native-f50-playable
   Require F50_NATIVE_STATIC_INPUT_PASS. This does not certify full PBR maps;
   --require-pbr-maps remains a separate strict gate. Runtime guards still apply.
   The old F50-only launcher checks path presence only; it cannot confirm the dashboard.
   Recommended: test one accepted car without enabling other installed slots.
   From the extracted ZIP (Windows, Python 3.10+; trusted asset digests from your own manifest):
   py -3 PREFLIGHT/run_verified_car.py --game-root "<test path>" --car-id 2 --body-sha256 <body SHA256> --dashboard-sha256 <dashboard SHA256>
   This is a read-only check. Add --launch to start that exact slot (2=F50; aliases select the same car).
   Use your chosen canonical ID 0-14 or 28. Omit --dashboard-sha256 only when no overlay is installed.
   Existing F50 body without embedded gauges needs its matching private dashboard; unverified inputs never launch.
   Optional --require-pbr-maps enables strict material checks. A digest does not prove variant, license,
   stereo or visual quality. Do not edit models while the game is running. No private assets are shipped.
   The old F50-only launcher and verified one-slot mode both keep other cars stock.
   Compare identical track/car/camera/refresh and capture both headset eyes.
   Do not interpret source CI or a queued candidate as a physical pass.
   Look for ATOMIC F50 FALLBACK, ATOMIC NATIVE F50 (CPU time), and
   CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED; queued EVENT alone is not a pass.
5. Restore using RESTORE-FERRARI16-ISOLATED.ps1 -GameRoot <test path> -BackupPath <printed backup>.
Keep logs private and review SOURCE SHA, PBR map counts, stereo receipt/fallback.
Static CI != Quest3 or VDXR stereo/framerate validation. HMD=UNTESTED.
"""

def digest(data):
    return hashlib.sha256(data).hexdigest()

def assert_binaries(items):
    assert_pe_image(items[PAYLOAD[0]], 0x14c, True, "game DLL must be PE x86")
    assert_pe_image(items[PAYLOAD[1]], 0x8664, False, "OpenXR host must be PE x64")

def source_items(root, dll, host):
    root = Path(root)
    result = {PAYLOAD[0]: Path(dll).read_bytes(),
              PAYLOAD[1]: Path(host).read_bytes()}
    for name in LAUNCHERS:
        result[f"LAUNCHERS/{name}"] = (root / "tools/ferrari16" / name).read_bytes()
    for name in PREFLIGHT:
        result[f"PREFLIGHT/{name}"] = (root / "tools/ferrari16" / name).read_bytes()
    for name in SCRIPTS:
        result[name] = (root / "tools/ferrari16" / name).read_bytes()
    for name in LICENSES:
        result[name] = (root / name).read_bytes()
    result["README_FIRST_KO.txt"] = README.encode("utf-8")
    return result

def contents_sha(items):
    return "".join(f"{digest(data)}  {name}\n"
                   for name, data in sorted(items.items())).encode("ascii")

def build_package(root, dll, host, source_sha, output):
    if not SOURCE_SHA_RE.fullmatch(source_sha):
        raise ValueError("source must be exact 40-char Git commit SHA")
    items = source_items(root, dll, host)
    assert_binaries(items)
    qa = {
        "Schema": 1, "TaskId": "EXT16-005", "BuildSourceSha": source_sha,
        "PackageType": "FERRARI16_ISOLATED_STATIC_TEST_ONLY",
        "RuntimeValidation": "UNTESTED", "Quest3HardwarePass": False,
        "Real16ModelAssetsValidated": False, "ThirdPartyModelsBundled": False,
        "ContentSha256": {name: digest(data) for name, data in sorted(items.items())},
    }
    items["QA.json"] = (json.dumps(qa, ensure_ascii=False, sort_keys=True, indent=2)
                        + "\n").encode("utf-8")
    items["SHA256SUMS.txt"] = contents_sha(
        {name: data for name, data in items.items() if name != "QA.json"})
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(output, "w") as archive:
        for name, data in sorted(items.items()):
            info = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            archive.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=6)
    verify_package(output, source_sha)
    output.with_suffix(output.suffix + ".sha256").write_text(
        f"{digest(output.read_bytes())}  {output.name}\n", encoding="ascii")
    return qa

def verify_package(path, source_sha=None):
    allowed = set(PAYLOAD) | set(STATIC_FILES) | {
        "README_FIRST_KO.txt", "QA.json", "SHA256SUMS.txt"}
    with zipfile.ZipFile(path) as archive:
        names = archive.namelist()
        if len(names) != len(set(names)) or set(names) != allowed:
            raise ValueError("missing, duplicate, or unauthorized package file")
        if archive.testzip() is not None:
            raise ValueError("corrupt ZIP member")
        items = {name: archive.read(name) for name in names}
    qa = json.loads(items["QA.json"])
    sha = qa.get("BuildSourceSha", "")
    if (qa.get("Schema") != 1 or qa.get("TaskId") != "EXT16-005" or
            qa.get("PackageType") != "FERRARI16_ISOLATED_STATIC_TEST_ONLY" or
            not SOURCE_SHA_RE.fullmatch(sha) or
            (source_sha is not None and source_sha != sha) or
            qa.get("RuntimeValidation") != "UNTESTED" or
            qa.get("Quest3HardwarePass") is not False or
            qa.get("Real16ModelAssetsValidated") is not False or
            qa.get("ThirdPartyModelsBundled") is not False):
        raise ValueError("unsafe or mismatched QA identity")
    hashed = {name: data for name, data in items.items()
              if name not in ("QA.json", "SHA256SUMS.txt")}
    expected = {name: digest(data) for name, data in sorted(hashed.items())}
    if qa.get("ContentSha256") != expected:
        raise ValueError("payload SHA256 mismatch")
    if items["SHA256SUMS.txt"] != contents_sha(hashed):
        raise ValueError("SHA256SUMS.txt mismatch")
    assert_binaries(items)
    return qa

def main():
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="operation", required=True)
    make = sub.add_parser("build")
    for flag in ("root", "dll", "host", "source-sha", "output"):
        make.add_argument("--" + flag, required=True)
    verify = sub.add_parser("verify")
    verify.add_argument("--package", required=True)
    verify.add_argument("--source-sha")
    args = parser.parse_args()
    if args.operation == "build":
        qa = build_package(args.root, args.dll, args.host, args.source_sha, args.output)
    else:
        qa = verify_package(args.package, args.source_sha)
    print("FERRARI16_PACKAGE_STATIC_PASS", qa["BuildSourceSha"],
          qa["RuntimeValidation"], "NO_PRIVATE_ASSETS")

if __name__ == "__main__":
    main()