#!/usr/bin/env python3
"""Check the simulator's recorded implementation of the three QNX IPC hops."""
from __future__ import annotations

import argparse
from bisect import bisect_left
from collections import Counter
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from host.oracle.replay import iter_events


def summarize(run):
    manifest = json.loads((run / 'manifest.json').read_text())
    pids = manifest['pids']
    decisions = list(iter_events(run / 'decisions.bin'))
    controller = [event for stream in ('ctl_rx0', 'ctl_rx1')
                  for event in iter_events(run / f'{stream}.bin')]
    plant = list(iter_events(run / 'plant_rx.bin'))
    bridge_pids = {pids['gproxy']}
    if restart := manifest.get('recovery'):
        bridge_pids.add(restart['new_pid'])
    streams = (
        ('bridge to supervisor', [row for row in decisions if row['kind'] == 3],
         bridge_pids, pids['gsup']),
        ('supervisor to controller', [row for row in controller if row['kind'] == 4],
         {pids['gsup']}, pids['gctl']),
        ('controller to plant', [row for row in plant if row['kind'] == 4],
         {pids['gctl']}, pids['gplant']),
    )
    hops = {}
    for name, events, allowed, receiver in streams:
        senders = Counter(row['peer'] for row in events)
        correct_receiver = all(row['pid'] == receiver for row in events)
        hops[name] = dict(messages=len(events), kernel_sender_pids=senders,
                          receiver_pid=receiver,
                          pass_=bool(events) and correct_receiver and set(senders) <= allowed)
    fault_modes = {}
    monitor = list(iter_events(run / 'monitor.bin'))
    end = (manifest.get('fault') or {}).get('t_ns', float('inf'))
    ages = [event['data'][5] for event in monitor
            if event['t_ns'] < end and event['data'][3] and event['data'][5] > 0]
    if fault := manifest.get('fault'):
        for stream in ('monitor', 'ctl'):
            events = monitor if stream == 'monitor' else list(iter_events(run / 'ctl.bin'))
            index = bisect_left([event['t_ns'] for event in events], fault['t_ns'])
            stop = next((event for event in events[index:] if event['code'] == 3), None)
            if stop:
                reason = stop['cmd_id'] if stream == 'monitor' else int(stop['data'][2])
                fault_modes[stream] = {'reason': reason,
                                       'delay_ms': (stop['t_ns'] - fault['t_ns']) / 1e6}
    result = dict(run_id=run.name, hops=hops, fault_modes=fault_modes)
    if ages:
        result['heartbeat'] = dict(live_samples=len(ages), max_age_ms=max(ages),
                                   timeout_samples=sum(event['t_ns'] < end and event['cmd_id'] == 2
                                                       for event in monitor))
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('runs', type=Path, nargs='+')
    results = [summarize(run) for run in parser.parse_args().runs]
    print(json.dumps(results, indent=2))
    raise SystemExit(0 if all(hop['pass_'] for result in results
                              for hop in result['hops'].values()) else 1)
