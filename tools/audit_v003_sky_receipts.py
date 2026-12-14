#!/usr/bin/env python3
"""Join same-run game sky draws and successful final XR receipts by frame ID."""
import argparse
from collections import Counter, defaultdict
import json
import re
from pathlib import Path

# nw= has up to four ordered bytes, earliest in the low byte. The high
# nibble of each byte is the R13 mask context, the low nibble an R7 exit.
_MASK = ("unmasked", "masked", "already_zero", "nested")
_CAUSE = (None, "binding_read_failed", "bound_shader", "missing_fvf",
          "screen_fvf", "transform_read_failed", "not_perspective",
          "semantic_veto", "depth_read_failed", "fixed_policy",
          "changed_shader", "changed_serial", "both_changed", "no_verified_rows")


def _reasons(word, flat):
    if not re.fullmatch("[0-9a-f]{8}", word) or not 0 < flat <= 0xffffffff:
        return []
    packed = int(word, 16)
    if bool(packed >> 31) != (flat > 4):
        return []
    packed &= 0x7fffffff
    reasons = []
    for _ in range(min(4, flat)):
        mask, cause = (packed >> 4) & 15, packed & 15
        if mask >= len(_MASK) or not 0 < cause < len(_CAUSE):
            return []
        reasons.append(_MASK[mask] + ":" + _CAUSE[cause])
        packed >>= 8
    return reasons if not packed else []


def _explain(rows, game, host, stamp):
    coverage, delivery, causes, fresh = Counter(), Counter(), Counter(), Counter()
    phases = defaultdict(lambda: [0, 0, 0, 0])
    for fields, duplicate, tick, frame, flat in rows:
        if "nw" not in fields:
            # Old captures, a periodic sample, or a full batch: no inference.
            coverage["untagged_rows"] += 1
            continue
        reasons = _reasons(fields["nw"], flat)
        if not reasons or duplicate or not re.fullmatch("[0-9]{1,20}", fields.get("epoch", "")):
            coverage["invalid_rows"] += 1
            continue
        coverage["tagged_rows"] += 1
        coverage["unsampled_draws"] += flat - len(reasons)
        causes.update(reasons)
        phases[fields["mode"]][int(fields["epoch"]) % 4] += 1
        if frame == 0:
            if fields.get("defer") == "1":
                delivery["deferred"] += 1
            elif fields.get("hold") == "1":
                delivery["held"] += 1
            else:
                delivery["not_published"] += 1
            continue
        # Stricter than legacy matching: require one stamped session, exactly
        # one source and one successful fresh direct receipt, and a clean pair.
        receipts = host.get(frame, ())
        clean = {"pending": str(frame), "direct": "1", "eligible": "1", "hold": "0",
                 "defer": "0", "bad": "0", "single": "0", "eyes": "3", "restore": "1",
                 "failure": "0", "hr": "00000000"}
        if (stamp and fields.get("build") == stamp and 0 < frame <= 0xffffffff and
                len(game[frame]) == len(receipts) == 1 and
                -25 <= receipts[0] - tick <= 500 and
                all(fields.get(k) == v for k, v in clean.items())):
            delivery["fresh_v2_direct"] += 1
            fresh.update(reasons)
        else:
            delivery["published_unconfirmed"] += 1
    return {"coverage": dict(coverage), "tagged_rows": dict(delivery),
            "draw_groups": [{"reason": label, "sampled_draws": count,
                             "fresh_v2_draws": fresh[label]}
                            for label, count in causes.most_common()],
            "tagged_rows_by_mode_epoch_mod4": dict(phases),
            "hmd_pixels": "unverified"}


def audit(game_text, host_text, *, explain_flat=False):
    game, host, totals = defaultdict(list), defaultdict(list), Counter()
    game_builds, host_builds = set(), set()
    flat_rows, host_starts = [], []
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
        if explain_flat and (flat > 0 or "nw" in d):
            duplicate = sum("=" in part for part in line.split()) != len(d)
            flat_rows.append((d, duplicate, tick, frame, flat))
        if frame:
            game[frame].append((tick, mode, rot, flat, single, bad))
    host_lines = host_text.splitlines()
    has_v2 = any("\tsky_receipt_v2\t" in line for line in host_lines)
    for line in host_lines:
        fields = line.split("\t")
        if explain_flat and len(fields) == 3 and fields[1] == "start":
            host_starts.append(fields[2])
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
    report = {"build_pair_checked": bool(game_builds and host_builds),
              "totals": dict(totals), "matched_per_game_mode": pairs if has_v2 else {},
              "legacy_freshness_unproven": pairs if not has_v2 else {}}
    if explain_flat:
        stamp = None
        if has_v2 and len(host_starts) == 1 and re.fullmatch("[0-9a-f]{12,40}", host_starts[0]):
            stamp = host_starts[0][:16]  # The game writes build=%.16s.
        report["flat_explanation"] = _explain(flat_rows, game, host, stamp)
    return report

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("field_game", type=Path)
    parser.add_argument("field_host", type=Path)
    parser.add_argument("--explain-flat", action="store_true",
                        help="summarize optional R13/R7 nw causes and fresh V2 submissions")
    args = parser.parse_args()
    def read(p):
        return p.read_text(encoding="utf-8-sig", errors="replace")
    try:
        result = audit(read(args.field_game), read(args.field_host), explain_flat=args.explain_flat)
    except ValueError as error:
        parser.error(str(error))
    print(json.dumps(result, indent=2, sort_keys=True))
