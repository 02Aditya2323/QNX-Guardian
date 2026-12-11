import tempfile
import unittest
from pathlib import Path
from host.oracle import replay
from host.scenario import compile_scenario, load


class RoadEvidence(unittest.TestCase):
    def test_sign_text_stays_on_host(self):
        scenario = load('school_zone')
        cfg = compile_scenario(scenario)
        self.assertIn('zone 15.0 45.0 4.2',cfg)
        self.assertNotIn(scenario['signs'][0]['text'],cfg)

    def test_bus_arm_and_signal_reach_target_config(self):
        self.assertIn('arm 4 6.0 30.0',compile_scenario(load('school_bus')))
        self.assertIn('phase 3 20.0',compile_scenario(load('red_light')))

    def test_versioned_reader_preserves_full_rate_evidence(self):
        header = replay.HDR2.pack(replay.MAGIC,3,100,1,2,1,0,0,*([0.0]*8),1)
        actor = replay.ACTOR.pack(12,4,16,5.25,0,0,8,2)
        body = header+actor+bytes(7*replay.ACTOR.size)+replay.TRAILER.pack(0,0,1,7)
        record = body+replay.ROAD.pack(3,30.5,12,1,1,*([0]*7))
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/'plant.bin'
            path.write_bytes(record*2)
            rows=list(replay.iter_records(path))
            self.assertEqual(len(rows),2)
            self.assertEqual(rows[0]['actors'][0]['flags'],1)
            self.assertEqual((rows[0]['signal_state'],rows[0]['signal_stop_x']),(3,30.5))
            self.assertEqual((rows[1]['contact'],rows[1]['contact_tick']),(12,1))
            path.write_bytes(record[:-1])
            with self.assertRaisesRegex(ValueError,'truncated'):
                list(replay.iter_records(path))
