#!/usr/bin/env python3
"""Record successive secure QNX demo trials against the release gate."""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
from subprocess import TimeoutExpired
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.check_manifest import verify
from scripts.run_experiment import run

CASES = {
    'act1': ('act1_overtake', None, None, False),
    'bridge_hang': ('empty', 18, 'ai_hang', False),
    'bridge_recovery': ('empty', 24, 'ai_crash', True),
}
RUNTIME_FILES = ('gplant', 'gctl', 'gsup', 'gobs', 'gproxy', 'faultctl')


def build_hashes():
    return {name: hashlib.sha256((ROOT / 'build/GD' / name).read_bytes()).hexdigest()
            for name in RUNTIME_FILES}


def acceptance_inputs():
    paths = ('image/secure/policy.bin', 'image/secure/ifs.bin',
             'scenarios/act1_overtake.yaml', 'scenarios/empty.yaml')
    return {path: hashlib.sha256((ROOT / path).read_bytes()).hexdigest() for path in paths}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--case', action='append', choices=CASES)
    parser.add_argument('--streak', type=int, default=20, choices=range(1, 21),
                        metavar='1-20')
    parser.add_argument('--attempts', type=int, default=25)
    parser.add_argument('--clock-mode', choices=('wall', 'virtual'), default='wall')
    args = parser.parse_args()
    if args.attempts < args.streak:
        parser.error('--attempts must allow at least the requested streak')

    cases = tuple(dict.fromkeys(args.case or CASES))
    timestamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S_%fZ')
    report = ROOT / 'results' / f'release-gate-{timestamp}.json'
    temp = report.with_suffix('.tmp')
    binaries = build_hashes()
    inputs = acceptance_inputs()
    streaks = dict.fromkeys(cases, 0)
    rows = []

    def save():
        data = dict(required_streak=args.streak, clock_mode=args.clock_mode,
                    build_hashes=binaries, acceptance_inputs=inputs,
                    streaks=streaks, complete=all(size >= args.streak for size in streaks.values()),
                    trials=rows)
        temp.write_text(json.dumps(data, indent=2) + '\n')
        temp.replace(report)

    save()
    print(report, flush=True)
    for attempt in range(1, args.attempts + 1):
        for case in cases:
            if streaks[case] == args.streak:
                continue
            scenario, duration, fault, recover = CASES[case]
            row = dict(case=case, attempt=attempt, verdict='INVALID', run_id=None)
            try:
                if build_hashes() != binaries or acceptance_inputs() != inputs:
                    raise RuntimeError('A runtime, scenario or secure image input changed during the gate')
                directory, verdict = run('GD', scenario, duration=duration, build=False,
                                         fault=fault, fault_at=10, recover=recover)
                manifest, errors = verify(directory)
                clock_mode = 'virtual' if '-icount' in manifest['qemu_args'] else 'wall'
                if clock_mode != args.clock_mode:
                    errors.append(f'expected {args.clock_mode} clock, got {clock_mode}')
                for name, digest in binaries.items():
                    if manifest['artifacts'].get(name, {}).get('sha256') != digest:
                        errors.append(f'runtime changed: {name}')
                for name, path in (('scenario', f'scenarios/{scenario}.yaml'),
                                   ('policy', 'image/secure/policy.bin'),
                                   ('kernel', 'image/secure/ifs.bin')):
                    if manifest['artifacts'].get(name, {}).get('sha256') != inputs[path]:
                        errors.append(f'input changed: {name}')
                missing = []
                if fault and verdict['verdict'] == 'PASS':
                    response = verdict.get('fault_response') or {}
                    missing = [name for name in ('T_brake_cmd', 'T_decel', 'T_stop')
                               if response.get(name) is None]
                row.update(run_id=directory.name,
                           verdict='INVALID' if errors or missing else verdict['verdict'],
                           reasons=errors + verdict.get('invalid', []) +
                           [f'missing {name}' for name in missing],
                           plant_overrun_rate=verdict.get('plant_overrun_rate'),
                           plant_max_release_gap_ns=verdict.get('plant_max_release_gap_ns'),
                           validation_ns=verdict.get('validation_ns'))
            except (OSError, RuntimeError, TimeoutExpired, ValueError) as error:
                row['reasons'] = [str(error)]
            streaks[case] = streaks[case] + 1 if row['verdict'] == 'PASS' else 0
            rows.append(row)
            save()
            print(f'{case}: {row["verdict"]} ({streaks[case]}/{args.streak} consecutive)',
                  flush=True)
            if build_hashes() != binaries or acceptance_inputs() != inputs:
                return 1
        if all(size >= args.streak for size in streaks.values()):
            return 0
    return 1


if __name__ == '__main__':
    raise SystemExit(main())
