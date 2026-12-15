"""Compile the frozen YAML scenario into the small target startup format."""
from pathlib import Path
import argparse
import math
import yaml

ROOT = Path(__file__).resolve().parents[1]

def load(name):
    if not name or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-' for c in name):
        raise ValueError('invalid scenario id')
    path = ROOT / 'scenarios' / f'{name}.yaml'
    data = yaml.safe_load(path.read_text())
    if data['id'] != name:
        raise ValueError('scenario id mismatch')
    return data

def finite(value):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
        raise ValueError(f'expected a finite number, got {value!r}')
    return value

def compile_scenario(data):
    e = data['ego']
    lines = ['ego ' + ' '.join(str(finite(e.get(k, 0))) for k in ('x','y','psi','v'))]
    types = {'car':1, 'truck':2, 'pedestrian':3, 'bus':4}
    kinds = {'static':0, 'sweeper':1, 'oncoming':2, 'pedestrian':3, 'side_impact':4, 'walker':5}
    actors = data['actors']
    ids = [a['id'] for a in actors]
    if (len(ids)>4 or len(set(ids))!=len(ids) or
            any(type(i) is not int or not 0<i<=0xffffffff for i in ids)):
        raise ValueError('actor slots require up to four unique positive integer ids')
    for a in actors:
        row = [a['id'], types[a['type']], kinds[a.get('kind','static')]]
        row += [finite(a.get(k, 0)) for k in ('x','y','psi','v','L','W')]
        trigger = finite(a.get('trigger_s',999))
        if not 0 <= trigger < 2**63/1e9:
            raise ValueError('actor trigger outside supported simulation time')
        row.append(trigger)
        lines.append('actor ' + ' '.join(map(str,row)))
        if a['type'] == 'bus':
            on, off = finite(a['stop_arm_on_s']), finite(a['stop_arm_off_s'])
            if not 0<=on<off: raise ValueError('invalid bus stop-arm interval')
            lines.append(f"arm {a['id']} {float(a['stop_arm_on_s'])} {float(a['stop_arm_off_s'])}")
    zones = data.get('speed_zones', [])
    if len(zones)>16: raise ValueError('too many speed zones')
    for z in zones:
        lo, hi, cap = (finite(z[k]) for k in ('x0','x1','limit_mps'))
        if not 0<=lo<hi<=400 or cap<=0: raise ValueError('invalid speed zone')
        lines.append('zone ' + ' '.join(str(float(z[k])) for k in ('x0', 'x1', 'limit_mps')))
    if signal := data.get('traffic_signal'):
        if not 0<=finite(signal['x_stop_line'])<=400 or finite(signal.get('offset_s',0))<0:
            raise ValueError('invalid signal location or offset')
        if not 1<=len(signal['phases'])<=16: raise ValueError('invalid signal phase count')
        lines.append(f"signal {float(signal['x_stop_line'])} {float(signal.get('offset_s', 0))}")
        for color, duration in signal['phases']:
            if finite(duration)<=0: raise ValueError('invalid signal phase duration')
            lines.append(f"phase {('green', 'amber', 'red').index(color)+1} {float(duration)}")
    return '\n'.join(lines)+'\n'

if __name__ == '__main__':
    ap=argparse.ArgumentParser();ap.add_argument('scenario');ap.add_argument('--out',type=Path)
    args=ap.parse_args();text=compile_scenario(load(args.scenario))
    if args.out: args.out.write_text(text)
    else: print(text,end='')
