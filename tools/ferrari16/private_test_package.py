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
    "MANAGE-ASSETTO-CARS.ps1",
    "OPEN-ASSETTO-MANAGER.cmd",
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

[AC 차량 관리자] Windows PowerShell 5.1
아래 설치 절차대로 깨끗한 v0.03 테스트 사본을 만들고 설치하세요. 공식 게임 폴더에는 설치하지 마세요.
테스트 사본에서 OPEN-ASSETTO-MANAGER.cmd를 더블클릭하고 '차량 폴더 열기'를 누르세요.
ExternalCars\AssettoCorsa\Cars 아래에 사용 권한이 있는 원본 차량 폴더들을 그대로 복사한 뒤 새로고침하세요.
예: D:\OR-AC\ExternalCars\AssettoCorsa\Cars\my_f50\my_f50.kn5
AC 모델, 대체할 아웃런 차량, 스킨을 고른 뒤 VR로 실행하고 게임에서 같은 아웃런 차량을 고르세요.
스킨 폴더를 고르면 사용되는 원본 텍스처 이름에 맞는 DDS·PNG로 교체합니다. 원본 KN5나 스킨 파일을 변환·수정하지 않습니다.
맑은 유리와 호환 재질을 사용하고 기본색·디테일·노멀·반사 마스크를 아웃런 VR에서 처리합니다.
반사와 조명은 이 빌드의 근사 표현입니다. 아웃런 주행 중 실제 코스가 비치는 동적 반사나 AC/CSP 화면 일치를 보장하지 않습니다.
두 스킨을 같은 코스에서 비교하고 로그에 source=KN5와 KN5_AC_MATERIAL_SHADER가 나오는지 확인하세요.
앞유리는 운전석에서 보이는 면과 원본 투명도를 유지합니다. 콕핏에서 정면과 좌우를 봤을 때 밝기가 자연스러운지 확인하세요.
경주 중 순정으로 돌아가면 OutRun2006Tweaks.log에 반복되는 FALLBACK 줄을 확인하세요.
실행당 한 대만 바뀝니다. 순정 비교 버튼은 교체 없이 VR로 시작합니다. 외부차량 OVC는 필요 없습니다.
모델과 슬롯을 고른 것만으로 호환이 입증되진 않습니다. 양쪽 눈의 차체/유리/계기판을 확인하세요.

[AC-KN5 / F50 고정 시험 경로] Windows PowerShell 5.1
원본 v0.03 폴더에는 설치하지 마세요. 게임과 VR 호스트를 종료하고 이 ZIP을 별도 폴더에 풉니다.
압축 푼 폴더에서 아래 예시 경로를 바꿔 실행하세요. D:\OR-AC는 아직 없는 경로여야 합니다.
  .\PREPARE-FERRARI16-ISOLATED.ps1 -SourceRoot 'D:\OR-v003' -TestRoot 'D:\OR-AC'
  .\INSTALL-FERRARI16-ISOLATED.ps1 -GameRoot 'D:\OR-AC'
위 검증이 모두 성공한 경우에만 설치하세요. 백업 폴더는 이동하지 마세요. 관리자가 실행 전 설치 기록과 DLL·호스트·실행 파일을 대조합니다.
  .\INSTALL-FERRARI16-ISOLATED.ps1 -GameRoot 'D:\OR-AC' -Install

사용 권한이 있는 아세토 코르사 차량 폴더 하나를 그대로 복사하세요. 차체와 계기판 OVC는 필요 없습니다.
예: D:\OR-AC\ExternalCars\AssettoCorsa\F50\my_f50\my_f50.kn5
원본 data\analog_instruments.ini 또는 일반 data.acd를 그대로 읽습니다. 원본 파일은 수정하거나 변환하지 않습니다.

테스트 사본에서 아래 명령을 실행하고 게임에서 F50을 선택하세요.
  Set-Location -LiteralPath 'D:\OR-AC'
  .\RUN-FERRARI16-V003-PBR-TRACE.cmd ac-kn5
'vr'을 붙이거나 더블클릭하면 KN5 모드가 아닙니다. 일반 비교는 RUN-FERRARI16-V003-MODEL-OFF.cmd vr.
실행 전 검사는 폴더와 계기판 설정 파일만 확인합니다. KN5와 설정 내용은 게임이 읽을 때 검증합니다. 실패 시 임의로 암호를 풀거나 검사 조건을 변경하지 마세요.
암호화되지 않은 v5/v6 KN5와 내장 DDS용입니다. 속도와 RPM은 차량이 지정한 바늘로, 기어는 호환 디지털 표시 설정이 있을 때 그 위치에 내장 글꼴로 표시합니다. 기어 0은 대시(-)로 나타냅니다. 이 고정 시험 경로는 비교용 기본 텍스처만 그립니다. 스킨과 재질 셰이더는 위 차량 관리자로 실행하세요. AC 전용 글꼴, CSP, 핸들/바퀴 애니메이션, AC 물리·사운드는 지원하지 않습니다.
첫 주행은 양쪽 눈에서 차체, 앞유리, 속도·RPM 바늘, 변속 시 기어 표시를 순서대로 확인하세요. 유리, 계기판 또는 용량 검사를 통과하지 못하면 순정차가 유지됩니다. 로그에서 source=KN5와 FALLBACK을 확인하세요.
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