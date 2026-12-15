"""Export only presentation fields from the verified red-light recording."""
from bisect import bisect_left
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from host.oracle.replay import iter_events, iter_records

run = ROOT / 'results/20261215T122419_958982Z_llm_red_light_GD'
verdict = json.loads((run / 'verdicts.json').read_text())
assert verdict['verdict'] == 'PASS' and not verdict['invalid']
frames = []
timestamps = []
for f in iter_records(run / 'plant.bin'):
    tick = f['tick']
    timestamps.append(f['t_ns'])
    if not 13400 <= tick <= 18800 or tick % 10:
        continue
    e = f['ego']
    assert e['y'] == 1.75 and f['signal_stop_x'] == 200
    frames.append([round(e['x'], 4), round(e['v'], 4), f['mode'], f['signal_state'],
                   round(f['last_setpoint']['accel'], 3)])
assert len(frames) == 541
events = {e['seq']: e for e in iter_events(run / 'decisions.bin')}
turns = []
for r in map(json.loads, (run / 'planner.jsonl').read_text().splitlines()):
    if not 67 <= r['t_s'] <= 94:
        continue
    event = events[r['decision']['seq']]
    assert event['code'] == r['decision']['rule']
    # First plant tick at or after the decision, including inference latency.
    decision_s = (bisect_left(timestamps, event['t_ns']) + 1) / 200
    if decision_s > 94:
        continue
    turns.append(dict(t_s=decision_s, tag=r['tag'], reason=r['reason'],
                      llm={k:r['llm'].get(k) for k in ('model','latency_ms')},
                      proposal={k:r['proposal'][k] for k in ('action','x','y','speed')},
                      decision={k:r['decision'][k] for k in ('accepted','rule')}))
data = dict(run=run.name, verdict=verdict['verdict'],
            violations=sum(v['count'] for v in verdict['violations'].values()),
            frames=frames, turns=turns)
(ROOT / 'host/dashboard/src/clip.json').write_text(json.dumps(data, separators=(',', ':'))+'\n')
