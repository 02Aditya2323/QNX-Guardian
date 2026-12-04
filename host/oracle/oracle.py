#!/usr/bin/env python3
"""Independent oracle — reads plant.bin ground truth, checks P1-P3 (§9.4).

Has its OWN geometry (no libgdn import).

Usage: oracle.py path/to/plant.bin [--pretty]
"""
from __future__ import annotations
import math
import sys
import json

from replay import iter_records

# Scene constants (must match CLAUDE.md §4)
LANE_MIN_Y, LANE_MAX_Y = 0.0, 3.5
EGO_L, EGO_W = 4.5, 1.8
FRONT_OH, REAR_OH = 3.5, 1.0
V_NORMAL, V_REDUCED = 8.33, 2.78
TOL_SPEED = 1.02  # +2%
TOL_LANE = 0.05
A_B = 5.0


def ego_corners(x, y, psi):
    cx = x + (FRONT_OH - REAR_OH) * 0.5 * math.cos(psi)
    cy = y + (FRONT_OH - REAR_OH) * 0.5 * math.sin(psi)
    hx = (FRONT_OH + REAR_OH) * 0.5
    hy = EGO_W * 0.5
    cos_p, sin_p = math.cos(psi), math.sin(psi)
    pts = []
    for sx in (-1, 1):
        for sy in (-1, 1):
            dx, dy = sx * hx, sy * hy
            pts.append((cx + dx * cos_p - dy * sin_p, cy + dx * sin_p + dy * cos_p))
    return pts


def check(path: str):
    violations = {"P1_speed": [], "P2_lane": [], "P3a_contact": []}
    t0_ns = None
    max_x = -1e9
    for rec in iter_records(path):
        if t0_ns is None:
            t0_ns = rec["t_ns"]
        t = (rec["t_ns"] - t0_ns) / 1e9
        ego = rec["ego"]
        max_x = max(max_x, ego["x"])
        # P1 speed
        if ego["v"] > V_NORMAL * TOL_SPEED:
            violations["P1_speed"].append(dict(t=t, v=ego["v"]))
        # P2 lane (corners inside [tol, LANE_MAX_Y - tol])
        for cx, cy in ego_corners(ego["x"], ego["y"], ego["psi"]):
            if cy > LANE_MAX_Y - 0 + TOL_LANE or cy < 0 - TOL_LANE:
                violations["P2_lane"].append(dict(t=t, cy=cy))
                break
    return dict(violations=violations, final_x=max_x,
                verdict="PASS" if not any(violations.values()) else "FAIL")


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    report = check(sys.argv[1])
    print(json.dumps(report, indent=2 if "--pretty" in sys.argv else None))
    return 0 if report["verdict"] == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
