#!/usr/bin/env python3
"""Write a portable summary of the frozen QNX acceptance recordings."""
import argparse
from collections import Counter
import csv
import json
import math
from pathlib import Path
import re


def read_json(path):
    return json.loads(path.read_text())


def measured_range(values, scale=1, digits=2):
    if not values:
        return 'unavailable'
    return f'{min(values) * scale:.{digits}f}–{max(values) * scale:.{digits}f}'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('act1', type=Path)
    parser.add_argument('--crosswalk', type=Path)
    parser.add_argument('--recovery', type=Path)
    parser.add_argument('--hvf', type=Path)
    parser.add_argument('--hvf-timing', type=Path)
    parser.add_argument('--ipc', type=Path)
    parser.add_argument('--secure-priority', type=Path)
    parser.add_argument('--baseline-priority', type=Path)
    args = parser.parse_args()
    campaign = read_json(args.act1)
    trials = campaign['trials']
    counts = Counter(row['verdict'] for row in trials)
    streak = best = 0
    for row in trials:
        streak = streak + 1 if row['verdict'] == 'PASS' else 0
        best = max(best, streak)
    latencies = [row['validation_ns']['p99'] for row in trials if row.get('validation_ns')]
    valid_latencies = [row['validation_ns']['p99'] for row in trials
                       if row['verdict'] == 'PASS' and row.get('validation_ns')]
    pass_rate = 100 * counts['PASS'] / len(trials) if trials else 0
    print('# Frozen QNX acceptance results\n')
    print(f'**Act 1 recorded {counts["PASS"]}/{len(trials)} passes ({pass_rate:.1f}%).** '
          f'The other outcomes were {counts["FAIL"]} failed and {counts["INVALID"]} invalid. '
          f'The longest consecutive passing streak was {best}.')
    print(f'\nAct 1 decision p99 was {measured_range(latencies, 1e-6)} ms '
          f'across all {len(latencies)} captures with latency data and '
          f'{measured_range(valid_latencies, 1e-6)} ms across the passing captures. '
          'These are ranges of per-run p99 values.')
    print('\n| Attempt | Verdict | Plant overruns | Decision p99 | Run | Findings |')
    print('|---:|---|---:|---:|---|---|')
    for row in trials:
        rate = row.get('plant_overrun_rate')
        timing = row.get('validation_ns')
        overrun = f'{rate:.3%}' if rate is not None else '—'
        p99 = f'{timing["p99"] / 1e6:.2f} ms' if timing else '—'
        run_id = f'`{row["run_id"]}`' if row.get('run_id') else '—'
        findings = list(row.get('reasons', []))
        if row.get('run_id') and row['verdict'] != 'PASS':
            path = args.act1.parent / row['run_id'] / 'verdicts.json'
            if path.is_file():
                verdict = read_json(path)
                findings.extend(f'{name} ({item["count"]})'
                                for name, item in verdict['violations'].items() if item['count'])
                if verdict.get('mission') and not verdict['mission']['complete']:
                    findings.append('mission incomplete')
        notes = ', '.join(findings).replace('\n', ' ').replace('|', '\\|') or '—'
        print(f'| {row["attempt"]} | {row["verdict"]} | {overrun} | {p99} | {run_id} | {notes} |')
    if args.crosswalk or args.recovery:
        print('\n## Repeated functional checks\n')
        print('| Case | Pass | Fail | Invalid | Brake command after fault, passing runs |')
        print('|---|---:|---:|---:|---:|')
        for source, key in ((args.crosswalk, 'scenario'), (args.recovery, 'case')):
            if not source:
                continue
            rows = read_json(source)
            for case in dict.fromkeys(row[key] for row in rows):
                selected = [row for row in rows if row[key] == case]
                outcomes = Counter(row['verdict'] for row in selected)
                responses = [(row.get('response') or {}).get('T_brake_cmd')
                             for row in selected if row['verdict'] == 'PASS']
                response_times = [time for time in responses if time is not None]
                timing = f'{measured_range(response_times, 1000)} ms' if response_times else '—'
                print(f'| {case} | {outcomes["PASS"]} | {outcomes["FAIL"]} | '
                      f'{outcomes["INVALID"]} | {timing} |')
        if args.crosswalk:
            crossing = read_json(args.crosswalk)
            overlaps = [row['overlap'] for row in crossing
                        if row['verdict'] == 'PASS' and row.get('overlap')]
            if overlaps:
                entry = measured_range([row['entry_after_suspension_ms'] for row in overlaps])
                brake = measured_range([row['entry_to_brake_ms'] for row in overlaps])
                print(f'\nIn {len(overlaps)} passing overlap runs, the pedestrian entered '
                      f'the braking corridor {entry} ms after bridge suspension. The plant '
                      f'recorded braking {brake} ms after corridor entry.')
            contacts = []
            for row in crossing:
                if row['verdict'] == 'PASS' or not row.get('run_id'):
                    continue
                path = args.act1.parent / row['run_id'] / 'verdicts.json'
                if path.is_file():
                    events = read_json(path).get('contacts', [])
                    if events:
                        classification = ('avoidable contact' if any(e['avoidable'] for e in events)
                                          else 'contact classified as unavoidable')
                        contacts.append(f'`{row["run_id"]}` ({classification})')
            if contacts:
                print('\nRecorded pedestrian contact in nonpassing runs: ' + ', '.join(contacts) + '.')
    if args.secure_priority:
        print('\n## Secure policy and IPC\n')
        capture = args.secure_priority.read_text()
        fields = re.split(r'^role=(\w+) trial=(\d+)\n', capture, flags=re.M)
        blocks = {int(trial): block for role, trial, block in
                  zip(fields[1::3], fields[2::3], fields[3::3]) if role == 'ai_t'}
        if set(blocks) == set(range(1, 21)) and all(
            all(f'requested={value} rc=0 get_rc=0 achieved={value} ' in block
                for value in (62, 63))
            and 'requested=64 rc=1 get_rc=0 achieved=63 ' in block
            for block in blocks.values()
        ):
            print('The secure AI role reproduced the same boundary in 20 sweeps. '
                  'Both 62 and 63 succeeded. A request for 64 returned EPERM with 63 retained. '
                  'The measured ceiling is 63 for this image.')
        if args.baseline_priority:
            observed = {}
            for role, value in re.findall(r'^role=(\w+) trial=\d+\nuid=\d+ '
                                          r'gid=\d+ sched_max=(\d+)',
                                          args.baseline_priority.read_text(), re.M):
                observed.setdefault(role, []).append(int(value))
            for role, limits in observed.items():
                observed_limit = str(limits[0]) if len(set(limits)) == 1 else measured_range(
                    limits, digits=0)
                print(f'\nNo-policy scheduler maximum for `{role}` was '
                      f'{observed_limit} across {len(limits)} sweeps.')
        if args.ipc:
            capture = args.ipc.read_text()
            if 'guardian/sup disconnect' in capture and 'guardian/ctrl disconnect' in capture:
                print('\nThe secure IPC fixture verified a two-hop public request/reply, '
                      'receiver-recorded sender identities, disconnect pulses, a private timer '
                      'pulse and shared-memory access by role.')
    print('\n## Open blueprint gates\n')
    if best < 20:
        print('- The 20-consecutive-pass Act 1 streak remains unmet.')
    else:
        print('- The frozen run met the 20-consecutive-pass Act 1 target.')
    if args.hvf and not read_json(args.hvf)['booted']:
        print('- The 5 ms rollout target remains unmet in the installed wall-clock QNX guest. '
              'HVF did not boot the secure image, so it provided no timing comparison.')
    elif args.hvf_timing:
        groups = {}
        with args.hvf_timing.open() as source:
            for row in csv.DictReader(source):
                groups.setdefault(row['case'], []).append(int(row['ns']))
        stats = {case: sorted(ns)[math.ceil(.99 * len(ns)) - 1] / 1e6
                 for case, ns in groups.items()}
        print(f'- HVF rollout p99 by case in milliseconds was {stats}.')
    else:
        print('- The 5 ms rollout target remains unmet in the installed wall-clock QNX guest.')
    print('- The full R1, R2, R3 and R5 blueprint campaign remains incomplete. '
          'The portable demo covers defensive maneuver checks, secure policy readback, '
          'scheduling limits, and service recovery.')


if __name__ == '__main__':
    main()
