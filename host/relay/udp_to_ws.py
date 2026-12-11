#!/usr/bin/env python3
"""Read-only telemetry: UDP 7100 -> WS 8765 and localhost HTTP 8766/latest.
The HTTP endpoint also serves recorded evidence and dashboard assets.
"""
from __future__ import annotations
import asyncio
import json
import sys
import struct
import threading
from http.server import ThreadingHTTPServer,BaseHTTPRequestHandler
from pathlib import Path
from urllib.parse import urlparse,unquote

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from host.oracle.replay import EVENT, decode, decode_event, export
import websockets
latest=None
clients=set()

class HTTP(BaseHTTPRequestHandler):
    def do_GET(self):
        path=urlparse(self.path).path
        try:
            if path=='/latest':
                self.reply(latest or {},'application/json');return
            if path=='/runs':
                runs=[]
                for p in sorted((ROOT/'results').glob('*/manifest.json'),reverse=True):
                    d=json.loads(p.read_text());runs.append(dict(id=p.parent.name,config=d.get('config'),scenario=d.get('scenario')))
                self.reply(runs,'application/json');return
            if path.startswith('/runs/'):
                name=unquote(path.removeprefix('/runs/'))
                if '/' in name or name in ('.','..'):raise ValueError('invalid run id')
                run=ROOT/'results'/name
                self.reply(export(run),'application/json');return
            self.send_error(404)
        except (OSError,ValueError) as e:self.send_error(400,str(e))
    def reply(self,obj,content):
        data=json.dumps(obj,separators=(',',':')).encode();self.send_response(200)
        self.send_header('Content-Type',content);self.send_header('Content-Length',str(len(data)))
        self.send_header('Access-Control-Allow-Origin','*');self.end_headers();self.wfile.write(data)
    def log_message(self,*args):pass

class UDP(asyncio.DatagramProtocol):
    def datagram_received(self,data,addr):
        global latest
        try:
            if len(data) == EVENT.size:
                event = decode_event(data)
                if event['kind'] != 3:
                    return
                payload = {'type': 'event', **event}
            else:
                latest = decode(data)
                payload = latest
        except (ValueError, struct.error) as error:
            print(f'bad telemetry: {error}', file=sys.stderr)
            return
        if clients:
            websockets.broadcast(clients, json.dumps(payload, separators=(',', ':')))

async def handle(ws):
    clients.add(ws)
    try:
        if latest:await ws.send(json.dumps(latest))
        await ws.wait_closed()
    finally:clients.discard(ws)

async def main():
    threading.Thread(target=ThreadingHTTPServer(('127.0.0.1',8766),HTTP).serve_forever,daemon=True).start()
    loop=asyncio.get_running_loop();await loop.create_datagram_endpoint(UDP,local_addr=('127.0.0.1',7100))
    async with websockets.serve(handle,'127.0.0.1',8765,max_size=1024):
        print('Guardian relay: UDP 7100, WS 8765, HTTP 8766',flush=True)
        await asyncio.Future()

if __name__=='__main__':asyncio.run(main())
