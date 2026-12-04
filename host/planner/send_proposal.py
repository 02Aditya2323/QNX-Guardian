#!/usr/bin/env python3
"""Send one JSON PROPOSAL to gproxy on localhost:17000 (QEMU hostfwd -> guest:7000).

Usage:
    send_proposal.py <action> [kv ...]
    send_proposal.py follow_lane lane=ego x=120 speed=8.3
    send_proposal.py goto x=70 y=5.25 speed=8.3
    send_proposal.py stop_at x=120
    send_proposal.py stop
"""
from __future__ import annotations
import json
import socket
import sys
import time

DEFAULTS = {"v": 2, "state_seq_seen": 0}


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    action = sys.argv[1]
    msg: dict[str, object] = {**DEFAULTS, "seq": int(time.time()) & 0xFFFF, "action": action}
    for kv in sys.argv[2:]:
        if "=" not in kv:
            print(f"bad arg {kv!r}", file=sys.stderr)
            return 2
        k, v = kv.split("=", 1)
        try:
            msg[k] = float(v) if any(c in v for c in ".eE") else int(v)
        except ValueError:
            msg[k] = v
    line = (json.dumps(msg) + "\n").encode()
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.settimeout(2.0)
    s.connect(("127.0.0.1", 17000))
    s.sendall(line)
    s.close()
    print("sent:", line.decode().strip())
    return 0


if __name__ == "__main__":
    sys.exit(main())
