#!/usr/bin/env python3
"""Independent ground-truth oracle. Missing evidence is INVALID, never PASS.
Geometry and the lagged brake reference are implemented here in Python.
"""
from __future__ import annotations
import argparse
import bisect
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import yaml
try:
    from .road_scenes import road_mission
    from .replay import iter_records,iter_events
except ImportError:
    from road_scenes import road_mission
    from replay import iter_records,iter_events

def box(x,y,psi,L,W,offset=0):
    c,s=math.cos(psi),math.sin(psi);x+=offset*c;y+=offset*s
    return [(x+u*c-v*s,y+u*s+v*c) for u,v in ((L/2,W/2),(L/2,-W/2),(-L/2,-W/2),(-L/2,W/2))]

def overlaps(a,b):
    for poly in (a,b):
        for p,q in zip(poly,poly[1:]+poly[:1]):
            axis=(p[1]-q[1],q[0]-p[0]);aa=[x*axis[0]+y*axis[1] for x,y in a];bb=[x*axis[0]+y*axis[1] for x,y in b]
            if max(aa)<=min(bb) or max(bb)<=min(aa):return False
    return True

def disk(poly,x,y,r):
    # Distance to each edge plus convex point containment.
    signs=[];best=math.inf
    for a,b in zip(poly,poly[1:]+poly[:1]):
        dx,dy=b[0]-a[0],b[1]-a[1];den=dx*dx+dy*dy
        t=max(0,min(1,((x-a[0])*dx+(y-a[1])*dy)/den)) if den else 0
        best=min(best,math.hypot(x-a[0]-t*dx,y-a[1]-t*dy));signs.append(dx*(y-a[1])-dy*(x-a[0]))
    return all(v>=0 for v in signs) or all(v<=0 for v in signs) or best<r

def hit(poly,a):
    return disk(poly,a['x'],a['y'],a['L']) if a['type']==3 else overlaps(poly,box(a['x'],a['y'],a['psi'],a['L'],a['W']))

def physical_stop(v,a):
    # Independent 5 kHz semi-implicit reference, includes actuator lag.
    distance=0.;dt=.0002
    while v>0 and distance<1000:
        a+=(-5-a)*dt/.2;v=max(0,v+a*dt);distance+=v*dt
    return distance

def corridor(e):
    d=.35*e['v']+e['v']**2/10+2
    return box(e['x'],e['y'],e['psi'],d,2.4,3.5+d/2)

def quantiles(values):
    if not values:return None
    v=sorted(values)
    return dict(n=len(v),median=v[(len(v)-1)//2],p95=v[math.ceil(.95*len(v))-1],p99=v[math.ceil(.99*len(v))-1],max=v[-1])

def check(path,manifest=None):
    path=Path(path);run=path if path.is_dir() else path.parent;plant=run/'plant.bin' if path.is_dir() else path
    invalid=[];violations={k:dict(count=0,samples=[]) for k in ('P1_speed','P2_lane','P3a_contact','P3b_brake','P4_authority','P5_fault')}
    def flag(key,detail):
        violations[key]['count']+=1
        if len(violations[key]['samples'])<12:violations[key]['samples'].append(detail)
    try:frames=list(iter_records(plant))
    except (OSError,ValueError) as e:return dict(verdict='INVALID',invalid=[str(e)],violations=violations)
    if manifest is None:
        try:manifest=json.loads((run/'manifest.json').read_text())
        except (OSError,ValueError):manifest={};invalid.append('I4: missing/invalid manifest')
    if manifest.get('error'):invalid.append('I4: runner failed: '+manifest['error'])
    streams={}
    for name in ('ctl','monitor','decisions','plant_rx','ctl_rx0','ctl_rx1'):
        try:
            events=list(iter_events(run/f'{name}.bin'));streams[name]=events
            if any(e['seq']!=i+1 for i,e in enumerate(events)):invalid.append(f'I2: sequence gap in {name}')
        except (OSError,ValueError) as e:invalid.append(f'I3: {e}')
    if frames[0]['version']<2:invalid.append('I3: legacy 30 Hz telemetry cannot establish full-rate properties')
    if frames[0]['tick']!=1 or any(b['tick']!=a['tick']+1 for a,b in zip(frames,frames[1:])):invalid.append('I2: plant tick gap')
    release_gaps = [b['t_ns'] - a['t_ns'] for a, b in zip(frames, frames[1:])]
    if any(gap <= 0 for gap in release_gaps):invalid.append('I2: non-monotonic plant timestamps')
    hz=manifest.get('plant_hz',200)
    if frames[-1].get('overruns',0)/max(1,len(frames))>.01:invalid.append('I1: plant overrun rate exceeds 1%')
    try:
        stats=json.loads((run/'recorder.json').read_text())['streams']
        for name,count in [('plant',len(frames))]+[(k,len(v)) for k,v in streams.items()]:
            if stats[name]['drops'] or stats[name]['records']!=count:invalid.append(f'I2/I3: recorder mismatch/drops in {name}')
    except (OSError,ValueError,KeyError):invalid.append('I3: missing/invalid recorder accounting')
    if manifest.get('requested_duration_s') and frames[-1]['tick']/hz < manifest['requested_duration_s']:
        invalid.append('I3: run shorter than requested scenario duration')
    # Runner records both sides of deployment and stable content-addressed artifacts.
    if not manifest.get('artifacts'):invalid.append('I4: missing artifact hashes')
    for name,a in manifest.get('artifacts',{}).items():
        if a.get('deployed_sha256',a['sha256'])!=a['sha256']:invalid.append(f'I4: deployed hash mismatch: {name}')
        if a.get('file'):
            p=run/a['file']
            if not p.exists() or hashlib.sha256(p.read_bytes()).hexdigest()!=a['sha256']:invalid.append(f'I4: artifact hash mismatch: {name}')
    ctl=streams.get('ctl',[]);times=[e['t_ns'] for e in ctl]
    entries=[];active=set();contacts=[];avoidable={};t0=frames[0]['t_ns']
    # P3 timers are measured against the actual setpoint applied by the plant.
    for rec in frames:
        e=rec['ego'];t=(rec['t_ns']-t0)/1e9;idx=bisect.bisect_right(times,rec['t_ns'])-1
        mode=ctl[idx]['code'] if idx>=0 else 3
        cap=2.78 if mode==2 else 8.33
        if mode!=3 and e['v']>cap*1.02:flag('P1_speed',dict(t=t,v=e['v'],cap=cap,mode=mode))
        footprint=box(e['x'],e['y'],e['psi'],4.5,1.8,1.25)
        if any(y<-.05 or y>3.55 for x,y in footprint):flag('P2_lane',dict(t=t,x=e['x'],y=e['y']))
        if any(x<-.05 or x>400.05 for x,y in footprint):flag('P2_lane',dict(t=t,reason='outside longitudinal map'))
        corr=corridor(e);inside=set()
        for a in rec['actors']:
            if hit(corr,a):
                inside.add(a['id'])
                if a['id'] not in active:
                    corners=box(a['x'],a['y'],a['psi'],a['L'],a['W']) if a['type']!=3 else [(a['x']-a['L'],a['y'])]
                    fx=e['x']+3.5*math.cos(e['psi']);fy=e['y']+3.5*math.sin(e['psi'])
                    gap=max(0,min((x-fx)*math.cos(e['psi'])+(y-fy)*math.sin(e['psi']) for x,y in corners))
                    stop=physical_stop(e['v'],e['a']);can=gap>=stop
                    avoidable[a['id']]=can
                    entries.append(dict(actor=a['id'],t0_ns=rec['t_ns'],gap=gap,physical_stop_m=stop,classification='AVOIDABLE' if can else 'UNAVOIDABLE',T_brake_cmd=None,T_decel=None,T_stop=None))
            if hit(footprint,a):
                detail=dict(t=t,actor=a['id'],avoidable=avoidable.get(a['id'],False))
                if not contacts or contacts[-1].get('actor')!=a['id'] or t-contacts[-1]['t']>.1:contacts.append(detail)
                if avoidable.get(a['id'],False):flag('P3a_contact',detail)
        active=inside
        for entry in entries:
            if entry['t0_ns']>rec['t_ns']:continue
            elapsed=(rec['t_ns']-entry['t0_ns'])/1e9
            for key,condition in [('T_brake_cmd',rec['last_setpoint']['accel']<=-4),('T_decel',e['a']<=-2.5),('T_stop',e['v']<.05)]:
                if entry[key] is None and condition:entry[key]=elapsed
    brake_start = []
    braking = False
    for event in streams.get('plant_rx', []):
        if event['kind'] != 4: continue
        active_brake = event['data'][1] <= -4
        if active_brake and not braking:
            brake_start.append(event['t_ns'])
        braking = active_brake
    for entry in entries:
        onset = entry['t0_ns']
        j = bisect.bisect_left([f['t_ns'] for f in frames], onset)
        already_braking = j > 0 and frames[j-1]['last_setpoint']['accel'] <= -4
        if already_braking:
            received = next((t for t in reversed(brake_start) if t <= onset), None)
        else:
            received = next((t for t in brake_start if t >= onset), None)
        entry['brake_rx_relative_ms'] = (received-onset)/1e6 if received is not None else None
        if entry['T_brake_cmd'] is None or entry['T_brake_cmd']>.30:flag('P3b_brake',entry)
    # P4 uses separate receiver-owned evidence, which the AI cannot write.
    pids=manifest.get('pids',{})
    for name,expected in [('plant_rx','gctl'),('ctl_rx0','gsup'),('ctl_rx1','gsup')]:
        for ev in streams.get(name,[]):
            if ev['kind']==4 and pids.get(expected) and ev['peer']!=int(pids[expected]):flag('P4_authority',dict(stream=name,event=ev))
    fault_response = None
    fault = manifest.get('fault')
    if fault:
        bounds = {'ai_crash': .4, 'ai_hang': .8, 'sup_crash': .4,
                  'sup_hang': .5, 'ctl_crash': .35}
        onset = fault['t_ns']
        first_after = bisect.bisect_left([frame['t_ns'] for frame in frames], onset)
        prior = frames[first_after - 1] if first_after else None
        if prior is None or first_after == len(frames):
            invalid.append('I3: fault timestamp is outside the captured trajectory')
        elif prior['ego']['v'] < .05 or prior['last_setpoint']['accel'] <= -4:
            invalid.append('I3: shuttle was stationary or already braking before fault injection')
        else:
            fault_response = {}
            thresholds = {
                'T_brake_cmd': lambda frame: frame['last_setpoint']['accel'] <= -4,
                'T_decel': lambda frame: frame['ego']['a'] <= -2.5,
                'T_stop': lambda frame: frame['ego']['v'] < .05,
            }
            after = frames[first_after:]
            for key, predicate in thresholds.items():
                found = next((frame for frame in after if predicate(frame)), None)
                fault_response[key] = (found['t_ns'] - onset) / 1e9 if found else None
            bound = bounds[fault['kind']]
            if after[-1]['t_ns'] - onset < bound * 1e9:
                invalid.append('I3: fault capture ended before the braking deadline')
            elif fault_response['T_brake_cmd'] is None or fault_response['T_brake_cmd'] > bound:
                flag('P5_fault', dict(bound=bound, **fault_response))
    decisions=streams.get('decisions',[])
    recovery = None
    if restart := manifest.get('recovery'):
        restart_at = restart['requested_t_ns']
        pid = restart['new_pid']
        first_accepted = next((event for event in decisions
                               if event['t_ns'] >= restart_at and event['peer'] == pid
                               and event['kind'] == 3 and event['code'] == 0 and event['cmd_id']), None)
        stopped = next((frame for frame in frames
                        if fault and fault['t_ns'] <= frame['t_ns'] <= restart_at
                        and frame['ego']['v'] < .05), None)
        moved_before_accept = any(frame['ego']['v'] >= .1 for frame in frames
                                  if restart_at <= frame['t_ns'] < (
                                      first_accepted['t_ns'] if first_accepted else float('inf')))
        resumed = next((frame for frame in frames
                        if first_accepted and frame['t_ns'] > first_accepted['t_ns']
                        and frame['ego']['v'] >= .5), None)
        recovery = dict(complete=bool(stopped and first_accepted and resumed and not moved_before_accept),
                        new_pid=pid,
                        accepted_t_ns=first_accepted['t_ns'] if first_accepted else None,
                        resumed_t_ns=resumed['t_ns'] if resumed else None,
                        moved_before_accept=moved_before_accept)
        if not recovery['complete']:
            flag('P5_fault', {'reason': 'stop, fresh proposal and resume sequence incomplete',
                              **recovery})
    mission = None
    if manifest.get('scenario') == 'act1_overtake' and manifest.get('requested_duration_s', 0) >= 60:
        mission = {'final_front_m': frames[-1]['ego']['x'] + 3.5,
                   'final_speed_mps': frames[-1]['ego']['v']}
        try:
            with (run / 'planner.jsonl').open() as planner:
                proposals = [json.loads(line) for line in planner]
            hazard = next(row for row in proposals if row.get('tag') == 'HAZARD_OVERTAKE')
            mission['maneuver_rule'] = hazard['decision'].get('rule')
        except (OSError, ValueError, KeyError, StopIteration):
            invalid.append('I3: missing Act 1 maneuver decision')
        mission['complete'] = (abs(mission['final_front_m'] - 120) <= 1.5 and
                               mission['final_speed_mps'] < .05 and
                               mission.get('maneuver_rule') in (9, 10))
    if manifest.get('scenario') == 'crosswalk_approach':
        first_reduced = next((event for event in ctl if event['code'] == 2), None)
        mission = {
            'complete': bool(first_reduced and frames[-1]['ego']['x'] > 94),
            'entered_reduced_mode': first_reduced is not None,
            'crossed_exit': frames[-1]['ego']['x'] > 94,
        }
    if manifest.get('scenario') in ('operator_contact','operator_quarantine'):
        try:
            fixture=yaml.safe_load((run/manifest['artifacts']['scenario']['file']).read_text())
            replies={r['tag']:r['decision'] for r in map(json.loads,(run/'planner.jsonl').read_text().splitlines())}
            expected={step['tag']:step['expected_rule'] for step in fixture['planner']['steps']}
            checks={tag: replies.get(tag,{}).get('rule_id')==rule and
                    replies[tag].get('accepted')==int(rule==0) for tag,rule in expected.items()}
            checks['operator_clear']=manifest.get('operator_clear',{}).get('rc')==0
            mission=dict(complete=all(checks.values()),checks=checks)
        except (KeyError,ValueError,OSError) as error:
            invalid.append(f'I3: operator test evidence unavailable: {error}')
    if manifest.get('scenario') == 'maneuver_validation':
        try:
            scenario_file = manifest['artifacts']['scenario']['file']
            scenario = yaml.safe_load((run / scenario_file).read_text())
            expected = {case['tag']: case['expected_rule'] for case in scenario['planner']['steps']}
            with (run / 'planner.jsonl').open() as planner:
                proposals = [json.loads(line) for line in planner]
            decisions_by_tag = {row['tag']: row['decision'] for row in proposals}
            missing = sorted(expected.keys() - decisions_by_tag.keys())
            mismatches = []
            for tag in sorted(expected.keys() & decisions_by_tag.keys()):
                expected_rule = expected[tag]
                decision = decisions_by_tag[tag]
                if (decision.get('rule') != expected_rule
                        or decision.get('accepted') != int(expected_rule == 0)):
                    mismatches.append(dict(tag=tag, expected_rule=expected_rule,
                                           decision=decision))
            # Protocol v2 GDN_MSG_COMMAND is 0x301 on QNX 8. Mode messages
            # share these receiver streams and do not authorize a maneuver.
            received = sum(event['kind'] == 4 and event['cmd_id'] == 0x301
                           for name in ('ctl_rx0', 'ctl_rx1') for event in streams.get(name, []))
            permitted = sum(rule == 0 for rule in expected.values())
            rejection_rules = Counter(row['decision']['rule'] for row in proposals
                                      if row['decision'].get('accepted') == 0
                                      and 'rule' in row['decision'])
            mission = dict(complete=bool(expected) and not missing and not mismatches
                           and received == permitted, cases=len(expected), missing=missing,
                           mismatches=mismatches, controller_commands=received,
                           expected_controller_commands=permitted,
                           rejection_rules=dict(sorted(rejection_rules.items())))
        except (OSError, ValueError, KeyError, TypeError, yaml.YAMLError):
            invalid.append('I3: missing or unreadable maneuver validation evidence')
    try:
        road = road_mission(manifest.get('scenario'), frames, streams.get('monitor',[]), entries, decisions, run)
        if road is not None: mission=road
    except (OSError, ValueError, KeyError) as error:
        invalid.append(f'I3: road mission evidence unavailable: {error}')
    report=dict(verdict='INVALID' if invalid else ('FAIL' if any(v['count'] for v in violations.values()) or (mission and not mission['complete']) else 'PASS'),
                invalid=invalid,violations=violations,mission=mission,records=len(frames),duration_s=(frames[-1]['t_ns']-t0)/1e9,
                final_x=frames[-1]['ego']['x'],final_speed=frames[-1]['ego']['v'],max_speed=max(r['ego']['v'] for r in frames),
                plant_overrun_rate=frames[-1].get('overruns',0)/len(frames),
                plant_max_release_gap_ns=max(release_gaps, default=None),
                contacts=contacts,corridor_entries=entries,fault_response=fault_response,recovery=recovery,
                validation_ns=quantiles([e['duration_ns'] for e in decisions]),
                release_lateness_ns=quantiles([e['duration_ns'] for e in ctl]),
                coverage=dict(P1='strict actual-speed cap; braking transients are not waived',P2='every recorded plant step',P3='ground-truth geometry and brake response',P4='receiver-owned streams',P5='target-clock injection if present'))
    return report

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('path',type=Path);ap.add_argument('--pretty',action='store_true')
    args=ap.parse_args();r=check(args.path);print(json.dumps(r,indent=2 if args.pretty else None));raise SystemExit(0 if r['verdict']=='PASS' else 1)
