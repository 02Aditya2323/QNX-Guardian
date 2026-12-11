#!/usr/bin/env python3
"""Deterministic scripted proposals using guest simulation ticks, never an LLM."""
from __future__ import annotations
import argparse
import json
import socket
import sys
import time
from pathlib import Path
from urllib.request import urlopen
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT))
from host.scenario import load

def telemetry():
    with urlopen('http://127.0.0.1:8766/latest',timeout=2) as r:return json.load(r)

def proposal(msg):
    with socket.create_connection(('127.0.0.1',17000),timeout=2) as s:
        s.sendall((json.dumps(msg,allow_nan=False)+'\n').encode())
        f=s.makefile('rb');line=f.readline(4096)
        if not line:raise RuntimeError('proxy closed without a decision')
        return json.loads(line)

def drive(scenario,log,duration=None):
    plan=scenario['planner'];end=duration or scenario['duration_s'];fired=set();seq=0;last_follow=-100
    start_wall=time.monotonic();last_tick=0
    with open(log,'w') as f:
        while time.monotonic()-start_wall<end+30:
            r=telemetry()
            if not r or r['tick']==last_tick:time.sleep(.02);continue
            last_tick=r['tick'];t=r['tick']/r.get('plant_hz',200)
            if t>=end:break
            msg=None;tag='FOLLOW'
            for i,step in enumerate(plan.get('steps',[])):
                if i not in fired and t>=step['at_t']:
                    fired.add(i)
                    msg={k:v for k,v in step.items() if k not in ('at_t','tag','expected_rule')}
                    tag=step.get('tag','STEP')
                    break
            if msg is None and t-last_follow>=plan.get('repeat_follow_s',.5):
                # New safe commands also supply the deliberate recovery consent.
                if r['ego']['x']+3.5<119.5:
                    msg=dict(action='follow_lane',lane='ego',x=plan.get('follow_target',120),
                             speed=min(plan.get('follow_speed',8.3),2.78 if r.get('mode')!=1 else 8.3))
                last_follow=t
            if msg:
                seq+=1;msg.update(v=2,seq=seq,state_seq_seen=r['state_seq'])
                try:decision=proposal(msg)
                except (OSError,RuntimeError) as e:decision={'error':str(e)}
                f.write(json.dumps(dict(t_s=t,t_ns=r['t_ns'],tag=tag,proposal=msg,decision=decision))+'\n');f.flush()
            time.sleep(.03)
        else:raise TimeoutError('guest simulation failed to reach requested duration')

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('scenario');ap.add_argument('--log',default='/tmp/gdn-planner.jsonl');ap.add_argument('--duration',type=float)
    a=ap.parse_args();drive(load(a.scenario),a.log,a.duration)
