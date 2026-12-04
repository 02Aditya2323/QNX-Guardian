#!/usr/bin/env python3
"""Relay: UDP :7100 (gobs wire_t) -> WebSocket :8765 JSON frames.

The guest's 10.0.2.2 target is the host; we bind 0.0.0.0:7100.
"""
from __future__ import annotations
import asyncio
import json
import socket
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "oracle"))
from replay import HDR, ACTOR, MAX_ACTORS, RECORD_SIZE  # type: ignore

try:
    import websockets
except ImportError:
    print("pip install websockets", file=sys.stderr)
    sys.exit(2)


def parse(buf: bytes) -> dict:
    magic, version, t_ns, tick, ex, ey, epsi, ev, edelta, ea, ls, la, n = HDR.unpack(buf[: HDR.size])
    actors = []
    for i in range(min(n, MAX_ACTORS)):
        off = HDR.size + i * ACTOR.size
        aid, atype, ax, ay, apsi, av, al, aw = ACTOR.unpack(buf[off : off + ACTOR.size])
        actors.append(dict(id=aid, type=atype, x=ax, y=ay, psi=apsi, v=av, L=al, W=aw))
    return dict(t_ns=t_ns, tick=tick, ego=dict(x=ex, y=ey, psi=epsi, v=ev, delta=edelta, a=ea),
                last=dict(steer=ls, accel=la), actors=actors)


clients: set = set()


async def recv_udp():
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("0.0.0.0", 7100))
    sock.setblocking(False)
    loop = asyncio.get_event_loop()
    while True:
        try:
            buf = await loop.sock_recv(sock, 65535)
        except Exception:
            await asyncio.sleep(0.05); continue
        if len(buf) < RECORD_SIZE:
            continue
        msg = json.dumps(parse(buf))
        dead = []
        for ws in clients:
            try:
                await ws.send(msg)
            except Exception:
                dead.append(ws)
        for ws in dead:
            clients.discard(ws)


async def ws_handler(ws):
    clients.add(ws)
    try:
        async for _ in ws:
            pass
    finally:
        clients.discard(ws)


async def main():
    print("relay: UDP:7100 -> WS:8765", file=sys.stderr)
    async with websockets.serve(ws_handler, "0.0.0.0", 8765):
        await recv_udp()


if __name__ == "__main__":
    asyncio.run(main())
