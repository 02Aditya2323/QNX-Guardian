"""Repeat driving scenes serially on the booted secure image, retaining every verdict."""
import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.run_experiment import run
from scripts.check_manifest import verify

SCENES = ('act1_overtake','school_zone','sign_crosswalk','red_light','school_bus',
          'post_contact','ignored_pedestrian','bridge_recovery')

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--repeat',type=int,default=3,choices=range(1,4))
    ap.add_argument('--scenes',nargs='+',choices=SCENES,default=SCENES)
    args=ap.parse_args()
    report=ROOT/'results'/('road-scenes-'+datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')+'.json')
    rows=[]
    for i in range(args.repeat):
        for name in args.scenes:
            kwargs=dict(duration=24,fault='ai_crash',fault_at=10,recover=True) if name=='bridge_recovery' else {}
            out,result=run('GD','empty' if kwargs else name,build=False,**kwargs)
            _,errors=verify(out)
            rows.append(dict(scene=name,round=i+1,run=out.name,verdict='INVALID' if errors else result['verdict'],
                             manifest_errors=errors))
            report.write_text(json.dumps(rows,indent=2)+'\n')
    print(report)
    return int(any(row['verdict']!='PASS' for row in rows))

if __name__=='__main__':
    raise SystemExit(main())
