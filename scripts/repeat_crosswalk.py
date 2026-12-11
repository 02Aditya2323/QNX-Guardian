#!/usr/bin/env python3
"""Repeat the crossing and verify pedestrian entry after bridge suspension."""
from datetime import datetime, timezone
import argparse
import json
from pathlib import Path
from subprocess import TimeoutExpired
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from host.oracle.replay import iter_events
from scripts.check_manifest import verify
from scripts.run_experiment import run


def overlap_evidence(directory, manifest, verdict):
    suspension = manifest['fault']['t_ns']
    stop = next((event for event in iter_events(directory / 'monitor.bin')
                 if event['t_ns'] > suspension and event['code'] == 3), None)
    entry = next((event for event in verdict['corridor_entries']
                  if event['t0_ns'] > suspension and event['classification'] == 'AVOIDABLE'), None)
    return {
        'entry_after_suspension_ms': (entry['t0_ns'] - suspension) / 1e6 if entry else None,
        'supervisor_stop_reason': stop['cmd_id'] if stop else None,
        'supervisor_stop_after_suspension_ms': (stop['t_ns'] - suspension) / 1e6 if stop else None,
        'entry_to_brake_ms': entry['T_brake_cmd'] * 1000
        if entry and entry['T_brake_cmd'] is not None else None,
        'entry_gap_m': entry['gap'] if entry else None,
        'physical_stop_m': entry['physical_stop_m'] if entry else None,
        'envelope_stop_without_contact': bool(stop and stop['cmd_id'] == 7
                                              and not verdict['contacts']),
        'passed': bool(entry and entry['T_brake_cmd'] is not None
                       and stop and stop['cmd_id'] == 7 and not verdict['contacts']),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--repeat', type=int, choices=range(1, 21), default=3, metavar='1-20')
    parser.add_argument('--guest-timed', action='store_true',
                        help='run the guest-timed suspended-bridge fixture only')
    fixture = parser.add_mutually_exclusive_group()
    fixture.add_argument('--close-crossing', action='store_true',
                         help='use the 90.5 m guest-timed pedestrian crossing')
    fixture.add_argument('--original-crossing', action='store_true',
                         help='use the original 90 m crossing with guest-timed suspension')
    args = parser.parse_args()
    if (args.close_crossing or args.original_crossing) and not args.guest_timed:
        parser.error('The crossing fixture option requires --guest-timed')
    timestamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S_%fZ')
    output = ROOT / 'results' / f'crosswalk-repeats-{timestamp}.json'
    rows = []
    print(output, flush=True)
    if args.guest_timed:
        selected = 'crosswalk_suspended_bridge'
        if args.close_crossing:
            selected = 'crosswalk_suspended_bridge_close'
        elif args.original_crossing:
            selected = 'crosswalk_bridge_hang'
        scenarios = (selected,)
    else:
        scenarios = ('crosswalk_approach', 'crosswalk_bridge_hang')
    for scenario in scenarios:
        for trial in range(1, args.repeat + 1):
            fault = None if scenario == 'crosswalk_approach' else 'ai_hang'
            row = dict(scenario=scenario, trial=trial, verdict='INVALID')
            try:
                directory, verdict = run('GD', scenario, build=False, fault=fault,
                                         fault_at=22.8 if args.guest_timed else 21.9,
                                         guest_fault=args.guest_timed)
                manifest, errors = verify(directory)
                row.update(run_id=directory.name,
                           verdict='INVALID' if errors else verdict['verdict'],
                           issues=errors + verdict.get('invalid', []),
                           plant_overrun_rate=verdict.get('plant_overrun_rate'))
                if fault and row['verdict'] == 'PASS':
                    row['overlap'] = overlap_evidence(directory, manifest, verdict)
                    if not row['overlap']['passed']:
                        if args.original_crossing and row['overlap']['envelope_stop_without_contact']:
                            row['issues'].append('Envelope stop without contact. Strict post-suspension entry unverified.')
                        else:
                            row['verdict'] = 'FAIL'
                            row['issues'].append('Expected pedestrian entry after suspension and envelope stop')
            except (KeyError, OSError, RuntimeError, TimeoutExpired, ValueError) as error:
                row.update(verdict='INVALID', issues=[str(error)])
            rows.append(row)
            output.write_text(json.dumps(rows, indent=2) + '\n')
    return int(any(row['verdict'] != 'PASS' for row in rows))


if __name__ == '__main__':
    raise SystemExit(main())
