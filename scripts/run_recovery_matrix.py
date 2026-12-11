#!/usr/bin/env python3
"""Exercise service lifecycle failures in the local QNX simulator."""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
from subprocess import TimeoutExpired
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.run_experiment import run
from scripts.check_manifest import verify

CASES = {
    'ai_crash': (18, False),
    'ai_hang': (18, False),
    'ai_recovery': (24, True),
    'sup_crash': (18, False),
    'sup_hang': (18, False),
    'ctl_crash': (18, False),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--repeat', type=int, default=1, choices=range(1, 21),
                        metavar='1-20')
    parser.add_argument('--case', dest='cases', action='append', choices=CASES)
    args = parser.parse_args()
    cases = args.cases or list(CASES)
    timestamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S_%fZ')
    report = ROOT / 'results' / f'recovery-matrix-{timestamp}.json'
    rows = []
    for round_number in range(1, args.repeat + 1):
        for case in cases:
            duration, restart = CASES[case]
            fault = 'ai_crash' if restart else case
            try:
                directory, result = run('GD', 'empty', duration=duration, build=False,
                                        fault=fault, fault_at=10, recover=restart)
                _, manifest_errors = verify(directory)
                times = result.get('fault_response') or {}
                missing = [metric for metric in ('T_brake_cmd', 'T_decel', 'T_stop')
                           if times.get(metric) is None]
                row = dict(case=case, round=round_number, run_id=directory.name,
                           verdict=result['verdict'], response=times,
                           recovery=result.get('recovery'),
                           invalid=result.get('invalid', []))
                if manifest_errors:
                    row.update(verdict='INVALID', manifest_errors=manifest_errors)
                elif row['verdict'] == 'PASS' and missing:
                    row.update(verdict='FAIL', missing_observations=missing)
            except (OSError, RuntimeError, TimeoutExpired, ValueError) as error:
                row = dict(case=case, round=round_number, verdict='INVALID', error=str(error))
            rows.append(row)
            report.write_text(json.dumps(rows, indent=2) + '\n')
    print(report)
    return 0 if all(row['verdict'] == 'PASS' for row in rows) else 1


if __name__ == '__main__':
    raise SystemExit(main())
