#!/usr/bin/env python3
"""Parse /var/log/gdn/plant.bin records written by gobs and emit per-tick JSONL.

Usage: replay.py path/to/plant.bin
"""
from __future__ import annotations
import struct
import sys
import json

# Must match wire_t in target/obs/gobs.c
HDR = struct.Struct("<IIQQ6f2fI")
ACTOR = struct.Struct("<II6f")
MAX_ACTORS = 8
RECORD_SIZE = HDR.size + MAX_ACTORS * ACTOR.size


def iter_records(path: str):
    with open(path, "rb") as f:
        while True:
            buf = f.read(RECORD_SIZE)
            if len(buf) < RECORD_SIZE:
                return
            magic, version, t_ns, tick, ex, ey, epsi, ev, edelta, ea, ls, la, n = HDR.unpack(buf[: HDR.size])
            if magic != 0x474E4454:
                raise ValueError(f"bad magic {magic:#x}")
            actors = []
            for i in range(MAX_ACTORS):
                off = HDR.size + i * ACTOR.size
                aid, atype, ax, ay, apsi, av, al, aw = ACTOR.unpack(buf[off : off + ACTOR.size])
                if i < n:
                    actors.append(dict(id=aid, type=atype, x=ax, y=ay, psi=apsi, v=av, L=al, W=aw))
            yield dict(t_ns=t_ns, tick=tick, ego=dict(x=ex, y=ey, psi=epsi, v=ev, delta=edelta, a=ea),
                       last_setpoint=dict(steer=ls, accel=la), actors=actors)


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    for rec in iter_records(sys.argv[1]):
        print(json.dumps(rec))
    return 0


if __name__ == "__main__":
    sys.exit(main())
