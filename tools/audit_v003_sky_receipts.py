#!/usr/bin/env python3
"""Join same-run game sky draws and successful final XR receipts by frame ID."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path

def audit(game_text, host_text):
    game, host, totals = defaultdict(list), defaultdict(list), Counter()
    game_builds, host_builds = set(), set()
    for line in game_text.splitlines():
        if " sky_start epoch=" not in line:
            continue
        d = dict(part.split("=", 1) for part in line.split() if "=" in part)
        try:
            tick, mode, frame, rot, flat, single, bad = (int(d[k]) for k in (
                "tick", "mode", "published", "rot", "flat", "single", "bad"))
        except (KeyError, ValueError):
            totals["malformed_game"] += 1
            continue
        if d.get("build") not in (None, "unknown"):
            game_builds.add(d["build"])
        totals["game_rows"] += 1
        totals["game_flat_rows"] += flat > 0
        if frame:
            game[frame].append((tick, mode, rot, flat, single, bad))
    host_lines = host_text.splitlines()
    has_v2 = any("\tsky_receipt_v2\t" in line for line in host_lines)
    for line in host_lines:
        fields = line.split("\t")
        if len(fields) == 3 and fields[1] == "start" and fields[2] != "unknown":
            host_builds.add(fields[2])
        try:
            if len(fields) == 14 and fields[1] == "sky_receipt_v2":
                tick, _, mode, _, _, should, serial, frame, kind, layer, route, result, fresh, cached = fields
                if int(fresh) != 1 or int(cached) != 0 or int(kind) != 2:
                    totals["v2_not_proven_fresh"] += 1
                    continue
            elif not has_v2 and len(fields) == 12 and fields[1] == "sky_receipt":
                tick, _, mode, _, _, should, serial, frame, kind, layer, route, result = fields
            elif not has_v2 and len(fields) == 13 and fields[1] == "sky_handoff":
                tick, _, _, _, _, _, should, serial, frame, kind, layer, route, result = fields
            else:
                continue
            if not (int(should) == 1 and int(serial) == 1 and
                    int(layer) == 1 and int(result) == 0 and int(frame) != 0):
                continue
            # Only successful direct projection, not a held layer, fallback,
            # desktop quad, or a previously exported LastSubmitted value.
            if route not in ("projection-direct-r32-fast", "projection-direct-safe"):
                totals["other_successful_receipts"] += 1
                continue
            host[int(frame)].append(int(tick))
            totals["direct_receipts"] += 1
        except ValueError:
            totals["malformed_host"] += 1
    if game_builds and host_builds and (len(game_builds) != 1 or len(host_builds) != 1 or
            not any(a.startswith(b) or b.startswith(a) for a in game_builds for b in host_builds)):
        raise ValueError("game and host build identities differ or logs mix multiple builds")
    per_mode = defaultdict(Counter)
    for frame, rows in game.items():
        if len(rows) != 1:
            totals["ambiguous_frame_ids"] += 1
            continue
        tick, mode, rot, flat, single, bad = rows[0]
        # A separate consumer can submit after ring publication but before
        # the game's Present trace finishes on its own thread.
        if not any(-25 <= received-tick <= 500 for received in host.get(frame, ())):
            continue
        per_mode[mode].update({
            "matched": 1, "rot": int(rot > 0), "flat": int(flat > 0),
            "single": int(single > 0), "bad": int(bad > 0)})
    pairs = {m: dict(v) for m, v in sorted(per_mode.items())}
    return {"build_pair_checked": bool(game_builds and host_builds),
            "totals": dict(totals), "matched_per_game_mode": pairs if has_v2 else {},
            "legacy_freshness_unproven": pairs if not has_v2 else {}}

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("field_game", type=Path)
    parser.add_argument("field_host", type=Path)
    args = parser.parse_args()
    def read(p):
        return p.read_text(encoding="utf-8-sig", errors="replace")
    try:
        result = audit(read(args.field_game), read(args.field_host))
    except ValueError as error:
        parser.error(str(error))
    print(json.dumps(result, indent=2, sort_keys=True))
