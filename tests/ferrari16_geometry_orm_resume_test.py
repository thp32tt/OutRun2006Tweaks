#!/usr/bin/env python3
"""Exercise the real converter CLI: a resumed, private derivative keeps its size and channels."""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

from ferrari16_overlay_status_test import valid_v4

BAKER = Path(__file__).resolve().parents[1] / "tools/ferrari16/bake_geometry_orm.py"


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        private = root / "source" / "f50" / "test.ovc"
        private.parent.mkdir(parents=True)
        private.write_bytes(valid_v4(normal=True))
        fingerprint = hashlib.sha256(private.read_bytes()).hexdigest()
        target = root / "out" / "car_id_02.ovc"
        report = target.parent / "geometry_orm_report.json"

        def run(size, resume=False):
            return subprocess.run([sys.executable, str(BAKER), "--root", str(root / "source"),
                                   "--out", str(target.parent), "--car", "f50",
                                   "--size", str(size)] + (["--resume"] if resume else []),
                                  text=True, capture_output=True)

        first = run(64)
        assert first.returncode == 0, first.stderr
        generated = target.read_bytes()
        ok = run(64, resume=True)
        assert ok.returncode == 0 and target.read_bytes() == generated, ok.stderr
        before = report.read_bytes()
        assert json.loads(before)["cars"][0]["generated"] == 1
        wrong = run(256, resume=True)
        assert wrong.returncode != 0 and "size" in wrong.stderr.lower(), (
            "resumed 64px maps as a 256px bake", wrong.stdout, wrong.stderr)
        assert report.read_bytes() == before and target.read_bytes() == generated

        # Keep byte count, pixel data, source content, and outer OVC CRC valid;
        # swap R and B masks only in the newly generated map. Runtime would
        # read the AO from the wrong channel or refuse this generated DDS.
        bad = bytearray(generated)
        ref = bad.rindex(b"DDS ")
        struct.pack_into("<II", bad, ref + 92, 0x000000ff, 0x0000ff00)
        struct.pack_into("<I", bad, ref + 100, 0x00ff0000)
        struct.pack_into("<I", bad, 32, zlib.crc32(memoryview(bad)[36:]) & 0xffffffff)
        target.write_bytes(bad)
        wrong = run(64, resume=True)
        assert wrong.returncode != 0 and "DDS" in wrong.stderr, (
            "resumed a mismatched ORM DDS layout", wrong.stdout, wrong.stderr)
        assert report.read_bytes() == before and target.read_bytes() == bad
        assert hashlib.sha256(private.read_bytes()).hexdigest() == fingerprint
    print("FERRARI16_ORM_CLI_RESUME_SIZE_CHANNELS_PASS")


if __name__ == "__main__":
    main()
