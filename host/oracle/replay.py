#!/usr/bin/env python3
"""Strict readers for full-rate Guardian v2 evidence and legacy v1 telemetry."""
from __future__ import annotations
import argparse
import json
import math
import struct
from pathlib import Path

MAGIC=0x474E4454
HDR1=struct.Struct('<IIQQ8fI')
HDR2=struct.Struct('<IIQQ4I8fI')
ACTOR=struct.Struct('<II6f')
TRAILER=struct.Struct('<3QI')
ROAD=struct.Struct('<IfIQ8I')
EVENT=struct.Struct('<QQ6IQQ8f')
RECORD_SIZE=HDR2.size+8*ACTOR.size+TRAILER.size

def decode(buf):
    magic,version=struct.unpack_from('<II',buf)
    if magic!=MAGIC or version not in (1,2,3):raise ValueError('unknown plant magic/version')
    h=HDR2 if version>=2 else HDR1
    expected=h.size+8*ACTOR.size+(TRAILER.size if version>=2 else 0)
    if version==3:expected+=ROAD.size
    if len(buf)!=expected:raise ValueError('truncated plant record')
    vals=h.unpack_from(buf)
    _,_,t,tick=vals[:4]
    if version>=2:
        state_seq,mode,reason,flags=vals[4:8];values=vals[8:16];n=vals[16]
    else:
        state_seq,mode,reason,flags=tick*2,None,None,0;values=vals[4:12];n=vals[12]
    if n>8 or any(not math.isfinite(v) for v in values):raise ValueError('invalid plant fields')
    actors=[]
    for i in range(n):
        aid,kind,*v=ACTOR.unpack_from(buf,h.size+i*ACTOR.size)
        if any(not math.isfinite(x) for x in v):raise ValueError('nonfinite actor')
        actors.append(dict(id=aid,type=kind,**dict(zip(('x','y','psi','v','L','W'),v))))
    rec=dict(version=version,t_ns=t,tick=tick,state_seq=state_seq,mode=mode,reason=reason,flags=flags,
             ego=dict(zip(('x','y','psi','v','delta','a'),values[:6])),
             last_setpoint=dict(zip(('steer','accel'),values[6:])),actors=actors)
    if version>=2:
        overruns,late,count,sender=TRAILER.unpack_from(buf,h.size+8*ACTOR.size)
        rec.update(plant_hz=(flags>>16) or 200,overruns=overruns,release_late_ns=late,recv_count=count,sender_pid=sender)
    if version==3:
        state,line,contact,tick,*flags=ROAD.unpack_from(buf,RECORD_SIZE)
        rec.update(signal_state=state,signal_stop_x=line,contact=contact,contact_tick=tick)
        for actor,flag in zip(actors,flags):actor['flags']=flag
    return rec

def iter_records(path):
    with open(path,'rb') as f:
        first=f.read(8)
        if not first:raise ValueError('empty plant evidence')
        if len(first)!=8:raise ValueError('truncated header')
        magic,version=struct.unpack('<II',first)
        if magic!=MAGIC or version not in (1,2,3):raise ValueError('unknown plant magic/version')
        size=RECORD_SIZE if version>=2 else HDR1.size+8*ACTOR.size
        if version==3:size+=ROAD.size
        f.seek(0)
        while buf:=f.read(size):
            if len(buf)!=size:raise ValueError('truncated final plant record')
            yield decode(buf)

def decode_event(buf):
    if len(buf) != EVENT.size:
        raise ValueError('invalid event record size')
    seq, t, kind, code, pid, peer, state_seq, cmd_id, snapshot, duration, *data = EVENT.unpack(buf)
    if any(not math.isfinite(value) for value in data):
        raise ValueError('nonfinite event')
    return dict(seq=seq, t_ns=t, kind=kind, code=code, pid=pid, peer=peer,
                state_seq=state_seq, cmd_id=cmd_id, t_snapshot_ns=snapshot,
                duration_ns=duration, data=data)


def iter_events(path):
    with open(path, 'rb') as source:
        while record := source.read(EVENT.size):
            yield decode_event(record)


def export(run):
    records=list(iter_records(run/'plant.bin'))
    streams={}
    for name in ('ctl','monitor','decisions','plant_rx','ctl_rx0','ctl_rx1'):
        p=run/f'{name}.bin'
        if p.exists():streams[name]=list(iter_events(p))
    manifest=json.loads((run/'manifest.json').read_text()) if (run/'manifest.json').exists() else {}
    verdict_path = run / 'verdicts.rechecked.json'
    if not verdict_path.exists():
        verdict_path = run / 'verdicts.json'
    verdict = json.loads(verdict_path.read_text()) if verdict_path.exists() else {}
    if records[0]['version'] < 2:
        verdict = {'verdict': 'INVALID', 'invalid': ['Legacy sampled telemetry has incomplete evidence']}
    return dict(run_id=run.name,manifest=manifest,verdict=verdict,frames=records,events=streams)

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('path',type=Path);ap.add_argument('--export',type=Path)
    a=ap.parse_args()
    if a.path.is_dir():
        data=export(a.path)
        if a.export:a.export.write_text(json.dumps(data,separators=(',',':')))
        else:print(json.dumps(data))
    else:
        for r in iter_records(a.path):print(json.dumps(r))
