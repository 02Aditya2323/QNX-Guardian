#!/usr/bin/env python3
"""Verify content-addressed run artifacts and declared one-change knockouts."""
import argparse
import hashlib
import json
from pathlib import Path

FLAGS={'GD':[],'GDK':['GDN_NO_APP_SENDER_CHECK'],'KR1':['GDN_SUP_PASSTHROUGH'],'KR2':['GDN_NO_APP_SENDER_CHECK'],'KR3':[],'KR5A':['GDN_NO_HB'],'KR5B':['GDN_IGNORE_DISCONNECT'],'CG':[],'CGUID':[],'DEV':[]}
REFERENCES={'KR1':'GD','KR2':'GDK','KR3':'GD','KR5A':'GD','KR5B':'GD'}

def verify(run):
    run=Path(run);m=json.loads((run/'manifest.json').read_text());errors=[]
    if m.get('error'):errors.append('runner error: '+m['error'])
    if not m.get('artifacts'):errors.append('missing artifact hashes')
    for name,a in m.get('artifacts',{}).items():
        if not a.get('file'):errors.append(f'no preserved artifact for {name}');continue
        p=run/a['file']
        if not p.is_file() or hashlib.sha256(p.read_bytes()).hexdigest()!=a['sha256']:errors.append(f'artifact mismatch: {name}')
    return m,errors

def compare(reference,knockout):
    a,errors=verify(reference);b,other=verify(knockout);errors+=other;kind=b['config']
    if REFERENCES.get(kind)!=a['config']:errors.append('wrong reference configuration')
    for field in ('scenario','seed','host','plant_hz'):
        if a.get(field)!=b.get(field):errors.append('confounded field: '+field)
    for key in ('scenario','gplant','gctl','gsup','gobs','gproxy','gattack'):
        if key=='gsup' and kind in ('KR1','KR5A','KR5B'):continue
        if key=='gctl' and kind in ('KR5A','KR5B'):continue
        if key=='gplant' and kind=='KR5B':continue
        if a.get('artifacts',{}).get(key,{}).get('sha256')!=b.get('artifacts',{}).get(key,{}).get('sha256'):errors.append('unexpected binary/scenario difference: '+key)
    if kind in ('KR2','KR3'):
        def text(m,run):
            item=m.get('artifacts',{}).get('policy_text')
            return (Path(run)/item['file']).read_text() if item else None
        base=text(a,reference);changed=text(b,knockout)
        line='allow ai_t ctrl_t:channel connect;' if kind=='KR2' else 'allow ai_t self:ability { nonroot priority:1-253 };'
        if base is None or changed is None or changed.strip()!=base.strip()+'\n'+line:errors.append('policy is not the declared single-line knockout')
    elif a.get('artifacts',{}).get('policy')!=b.get('artifacts',{}).get('policy'):errors.append('unexpected policy change')
    return errors

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('run',type=Path);ap.add_argument('--reference',type=Path);a=ap.parse_args()
    errors=compare(a.reference,a.run) if a.reference else verify(a.run)[1]
    print(json.dumps({'valid':not errors,'errors':errors},indent=2));raise SystemExit(bool(errors))
