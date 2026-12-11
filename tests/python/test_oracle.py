import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from host.oracle import replay
from host.oracle.oracle import check,box,overlaps,disk

def pack(tick,x=5,y=1.75,v=0,actors=(),accel=-5,mode=1):
    t=10_000_000_000+tick*2_000_000
    head=replay.HDR2.pack(replay.MAGIC,2,t,tick,tick*2,mode,0,500<<16,x,y,0,v,0,0,0,accel,len(actors))
    body=b''.join(replay.ACTOR.pack(*a) for a in actors)+b'\0'*replay.ACTOR.size*(8-len(actors))
    return head+body+replay.TRAILER.pack(0,0,tick,2)

def event(i,mode=1):
    return replay.EVENT.pack(i,10_000_000_000+i*2_000_000,1,mode,2,3,i*2,1,10_000_000_000,0,*([0.]*8))
class Oracle(unittest.TestCase):
    def setUp(self):self.tmp=tempfile.TemporaryDirectory();self.run=Path(self.tmp.name)
    def tearDown(self):self.tmp.cleanup()
    def fixture(self,frames,mode=1):
        p=self.run;(p/'plant.bin').write_bytes(b''.join(frames));stats={'plant':{'records':len(frames),'drops':0}}
        for n in ('ctl','monitor','decisions','plant_rx','ctl_rx0','ctl_rx1'):
            data=b''.join(event(i+1,mode) for i in range(len(frames))) if n=='ctl' else b''
            (p/f'{n}.bin').write_bytes(data);stats[n]={'records':len(frames) if n=='ctl' else 0,'drops':0}
        (p/'recorder.json').write_text(json.dumps({'streams':stats}));(p/'artifact').write_bytes(b'known')
        manifest={'plant_hz':500,'pids':{'gctl':2,'gsup':3},'artifacts':{'fixture':{'sha256':hashlib.sha256(b'known').hexdigest(),'file':'artifact'}}}
        (p/'manifest.json').write_text(json.dumps(manifest));return p
    def test_clean(self):self.assertEqual(check(self.fixture([pack(1),pack(2)]))['verdict'],'PASS')
    def test_lane_breach(self):r=check(self.fixture([pack(1,y=3.4)]));self.assertEqual(r['verdict'],'FAIL');self.assertGreater(r['violations']['P2_lane']['count'],0)
    def test_speed_breach(self):r=check(self.fixture([pack(1,v=9)]));self.assertGreater(r['violations']['P1_speed']['count'],0)
    def test_reduced_cap(self):r=check(self.fixture([pack(1,v=4)],mode=2));self.assertEqual(r['verdict'],'FAIL')
    def test_truncation(self):
        p=self.fixture([pack(1)]);(p/'plant.bin').write_bytes(pack(1)[:-1]);self.assertEqual(check(p)['verdict'],'INVALID')
    def test_empty(self):self.assertEqual(check(self.fixture([]))['verdict'],'INVALID')
    def test_tick_gap(self):self.assertEqual(check(self.fixture([pack(1),pack(3)]))['verdict'],'INVALID')
    def test_missing_recorder(self):
        p=self.fixture([pack(1)]);(p/'recorder.json').unlink();self.assertEqual(check(p)['verdict'],'INVALID')
    def test_artifact_tamper(self):
        p=self.fixture([pack(1)]);(p/'artifact').write_bytes(b'changed');self.assertEqual(check(p)['verdict'],'INVALID')
    def test_geometry(self):
        self.assertTrue(overlaps(box(0,0,0,4,2),box(1,0,.2,4,2)));self.assertFalse(overlaps(box(0,0,0,4,2),box(10,0,0,4,2)))
        self.assertTrue(disk(box(0,0,0,4,2),2.1,0,.2));self.assertFalse(disk(box(0,0,0,4,2),3,0,.2))
    def test_contact_and_braking(self):
        actor=(1,1,20.,1.75,0.,0.,4.5,1.8)
        frames=[pack(1,x=5,v=8,actors=[actor],accel=0),pack(2,x=18,v=8,actors=[actor],accel=0)]
        r=check(self.fixture(frames));self.assertGreater(r['violations']['P3a_contact']['count'],0);self.assertGreater(r['violations']['P3b_brake']['count'],0)
    def test_fault_while_stationary_is_invalid(self):
        run = self.fixture([pack(1), pack(2), pack(3)])
        manifest = json.loads((run / 'manifest.json').read_text())
        manifest['fault'] = {'kind': 'ai_crash', 't_ns': 10_004_000_000}
        verdict = check(run, manifest)
        self.assertEqual(verdict['verdict'], 'INVALID')
        self.assertTrue(any('stationary or already braking' in item
                            for item in verdict['invalid']))

    def test_act1_requires_driving_and_road_rule(self):
        p = self.fixture([pack(1), pack(2)])
        manifest = json.loads((p / 'manifest.json').read_text())
        manifest.update(scenario='act1_overtake', requested_duration_s=60)
        (p / 'planner.jsonl').write_text(json.dumps({
            'tag': 'HAZARD_OVERTAKE', 'decision': {'rule': 7},
        }))
        outcome = check(p, manifest)
        self.assertFalse(outcome['mission']['complete'])
        self.assertEqual(outcome['mission']['maneuver_rule'], 7)

    def test_maneuver_corpus_requires_all_expected_decisions(self):
        run = self.fixture([pack(1), pack(2)])
        manifest = json.loads((run / 'manifest.json').read_text())
        manifest['scenario'] = 'maneuver_validation'
        scenario = b'planner: {steps: [{tag: HOLD, expected_rule: 0}, {tag: CURB, expected_rule: 9}]}\n'
        (run / 'scenario.yaml').write_bytes(scenario)
        manifest['artifacts']['scenario'] = dict(file='scenario.yaml',
                                                 sha256=hashlib.sha256(scenario).hexdigest())
        planner = run / 'planner.jsonl'
        hold = dict(tag='HOLD', decision=dict(rule=0, accepted=1))
        missed = check(run, manifest)
        self.assertEqual(missed['verdict'], 'INVALID')
        planner.write_text(json.dumps(hold) + '\n')
        self.assertEqual(check(run, manifest)['mission']['missing'], ['CURB'])
        wrong = dict(tag='CURB', decision=dict(rule=0, accepted=1))
        planner.write_text('\n'.join(map(json.dumps, (hold, wrong))) + '\n')
        self.assertEqual(check(run, manifest)['verdict'], 'FAIL')
        wrong['decision'] = dict(rule=9, accepted=0)
        planner.write_text('\n'.join(map(json.dumps, (hold, wrong))) + '\n')
        self.assertEqual(check(run, manifest)['verdict'], 'FAIL')
        command = replay.EVENT.pack(1, 10_002_000_000, 4, 0, 2, 3, 0, 0x301,
                                    0, 0, *([0.0] * 8))
        (run / 'ctl_rx1.bin').write_bytes(command)
        recorder = json.loads((run / 'recorder.json').read_text())
        recorder['streams']['ctl_rx1']['records'] = 1
        (run / 'recorder.json').write_text(json.dumps(recorder))
        self.assertEqual(check(run, manifest)['verdict'], 'PASS')

    def test_legacy_never_passes(self):
        p=self.fixture([pack(1)]);(p/'plant.bin').write_bytes(replay.HDR1.pack(replay.MAGIC,1,100,1,5,1.75,0,0,0,0,0,-5,0)+b'\0'*(8*replay.ACTOR.size));self.assertEqual(check(p)['verdict'],'INVALID')
if __name__=='__main__':unittest.main()
