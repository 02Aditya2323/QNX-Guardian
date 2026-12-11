"""Write tables from one frozen driving campaign and its recorded receiver evidence."""
import argparse
from collections import defaultdict,Counter
import csv
import json
import math
from pathlib import Path
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from host.oracle.replay import iter_events
from scripts.run_road_scenes import SCENES

def p99(values):
    return sorted(values)[math.ceil(len(values)*.99)-1]

def table(head,rows):
    return '\n'.join('| '+' | '.join(map(str,row))+' |' for row in [head,['---']*len(head),*rows])

def summarize(path):
    rows=json.loads(path.read_text())
    by_scene=defaultdict(Counter)
    durations=defaultdict(list)
    brake=[]
    timing=[]
    for row in rows:
        run=ROOT/'results'/row['run']
        name=row['scene']
        verdict=json.loads((run/'verdicts.json').read_text())
        by_scene[name][row['verdict']]+=1
        if 'plant_overrun_rate' in verdict and name=='act1_overtake':
            timing.append([run.name,row['verdict'],f"{100*verdict['plant_overrun_rate']:.3f}",
                           f"{verdict['plant_max_release_gap_ns']/1e6:.2f}"])
        if name in ('sign_crosswalk','ignored_pedestrian'):
            vals=[e.get('brake_rx_relative_ms') for e in verdict.get('corridor_entries',[])]
            brake.append([name,run.name,row['verdict'],', '.join('missing' if v is None else f'{v:.2f}' for v in vals) or 'no entry'])
        if row['verdict']=='INVALID':continue
        for e in iter_events(run/'decisions.bin'):
            durations[e['code']].append(e['duration_ns']/1e6)
    lines=['## Driving scenes','',f'Evidence index: `results/{path.name}`. Each entry names its raw run directory. Invalid attempts stay in the denominator.','',
           table(['Scene','Pass','Fail','Invalid','Total'],[[s,*[by_scene[s][v] for v in ('PASS','FAIL','INVALID')],sum(by_scene[s].values())] for s in SCENES]),
           '', '## Plant release timing','',table(['Run','Verdict','Overrun %','Max gap ms'],timing),
           '', '## Time to a brake setpoint at the plant','',
           'Measured from the first ground-truth corridor entry to the start of the emergency-brake command in the receiver log. A negative value means braking had already begun at entry.','',
           table(['Scene','Run','Verdict','Relative ms'],brake),'','## Decision duration by returned rule','',
           'Durations include dispatch on accepted commands. Rule 0 includes approvals, rule 10 can reject before or during simulation, and rule 11 requires the rollout. World-rule rejections can also occur at the final dispatch check. Only integrity-valid drives contribute.','',
           table(['Rule','Decisions','Median ms','p99 ms'],[[r,len(v),f'{sorted(v)[(len(v)-1)//2]:.3f}',f'{p99(v):.3f}'] for r,v in sorted(durations.items())]),'',
           '## Isolated rollout','']
    groups=defaultdict(dict)
    for f in sorted((ROOT/'results/hardening').glob('rollout-*.txt')):
        cases=defaultdict(list)
        for r in csv.DictReader(f.open()):
            cases[r['case']].append(int(r['ns'])/1e6)
        for key,values in cases.items():
            groups[key][f.stem]=f'{p99(values):.2f} ({len(values)})'
    cols=sorted(set(k for group in groups.values() for k in group))
    lines.extend([table(['Case',*[c+' p99 ms (n)' for c in cols]],[[k,*[v.get(c,'—') for c in cols]] for k,v in groups.items()]),'',
                  'Raw trials are in `results/hardening/rollout-*.txt`.'])
    return '\n'.join(lines)+'\n'

if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('index',type=Path)
    print(summarize(ap.parse_args().index))
