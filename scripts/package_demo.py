#!/usr/bin/env python3
"""Package real recorded data into a standalone judging demo and evidence archive."""
from __future__ import annotations

import argparse
import csv
import json
import math
from pathlib import Path
import re
import shutil
import sys
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from host.oracle.replay import export
from scripts.check_manifest import verify


def policy_evidence(folder):
    boot = (folder / 'boot.txt').read_text()
    if not boot.startswith('secure\n') or '(immutable)' not in boot:
        raise ValueError('An immutable secure boot is required')
    blocks = re.split(r'^(ai_t|sup_t|ctrl_t)$', (folder / 'channels.txt').read_text(), flags=re.M)
    path = {'ai_t': {'sup_t'}, 'sup_t': {'ctrl_t'}, 'ctrl_t': {'plant_t'}}
    for source, output in zip(blocks[1::2], blocks[2::2]):
        section = re.search(rf'^{source}  crc:[^\n]+\n((?:    [^\n]+\n)*)', output, re.M)
        if not section:
            raise ValueError(f'Missing policy output for {source}')
        destinations = set(re.findall(r'\b(?:sup|ctrl|plant|obs|ai)_t\b', section[1]))
        if destinations != path[source]:
            raise ValueError(f'Unexpected Guardian channel grants for {source}: {destinations}')
        del path[source]
    if path:
        raise ValueError('Missing channel grants in the capture')

    raw = (folder / 'priority.txt').read_text()
    measurements = [tuple(map(int, match)) for match in
                    re.findall(r'requested=(\d+) rc=(\d+) get_rc=0 achieved=(\d+)', raw)]
    if (not raw.startswith('uid=710 gid=760') or (63, 0, 63) not in measurements or
            (64, 1, 63) not in measurements or any(result != 1 or achieved > 63
                                                      for request, result, achieved in measurements
                                                      if request > 63)):
        raise ValueError('Priority probe did not reproduce the AI ceiling')
    count = sum(request > 63 for request, _, _ in measurements)
    return [
        {'title': 'IMMUTABLE POLICY', 'detail': boot.splitlines()[1]},
        {'title': 'GUARDIAN CHANNEL GRANTS',
         'detail': 'AI bridge → supervisor → controller → plant. The AI role has only the supervisor grant among Guardian process types.'},
        {'title': 'MEASURED PRIORITY CEILING',
         'detail': f'AI reached 63. All {count} tested requests above 63 returned EPERM.'},
    ]


def portable_frames(recording):
    # Keep the initial and final frames, and approximately 20 visual frames per
    # second. Full-rate ground truth remains in the evidence archive.
    frames = recording['frames']
    stride = max(1, frames[0].get('plant_hz', 200) // 20)
    recording['frames'] = frames[::stride]
    if recording['frames'][-1] is not frames[-1]:
        recording['frames'].append(frames[-1])
    # Replay uses ctl and decisions. Receiver streams remain in the raw archive.
    recording['events'] = {key: recording['events'].get(key, []) for key in ('ctl', 'decisions')}
    return recording


def build_replay(dist, data, destination):
    html = (dist / 'index.html').read_text()
    js = re.search(r'<script type="module"[^>]*src="([^"]+)"></script>', html)
    css = re.search(r'<link rel="stylesheet"[^>]*href="([^"]+)">', html)
    if not js or not css:
        raise ValueError('Build the Vite dashboard before packaging')
    javascript = (dist / js[1].lstrip('/')).read_text().replace('</script', r'<\/script')
    stylesheet = (dist / css[1].lstrip('/')).read_text()
    html = html.replace(js[0], '')
    html = html.replace(css[0], f'<style>{stylesheet}</style>')
    safe_json = json.dumps(data, separators=(',', ':')).replace('<', r'\u003c')
    html = html.replace('</body>', '<script type="application/json" id="guardian-recordings">'
                        + safe_json + '</script>\n<script type="module">' + javascript
                        + '</script>\n</body>')
    destination.write_text(html)


def scorecard(act1, recovery, hang, policy, crosswalk=None, corpus=(), timing=None, gate=None):
    full_stop = recovery['verdict']['fault_response']
    hang_stop = hang['verdict']['fault_response']
    front = act1['verdict']['mission']['final_front_m']
    crossing_row = ''
    if crosswalk:
        crossing_row = ('| Crosswalk | Entered reduced mode within the speed cap '
                        f'and cleared the crossing. | `{crosswalk["run_id"]}` |\n')
    appendix = ''
    active_ages = [event['data'][5] for event in act1['events'].get('monitor', [])
                   if event['data'][3] and event['data'][5] > 0]
    if active_ages:
        appendix += f'\nMaximum connected heartbeat age during Act 1 was {max(active_ages):.2f} ms.\n'
    if corpus:
        appendix += (
            f'\nThe secure maneuver suite passed in {len(corpus)} recordings. Each\n'
            f'checked {corpus[0]["verdict"]["mission"]["cases"]} scripted decisions '
            'against the controller receive log.\n'
        )
    if timing:
        appendix += '\nIsolated rollout p99 on this QEMU guest\n\n'
        appendix += '| Case | p99 | Trials |\n|---|---:|---:|\n'
        for name, measurements in timing.items():
            n = len(measurements)
            p99_ms = sorted(measurements)[math.ceil(n * .99) - 1] / 1e6
            appendix += f'| {name.replace("_", " ")} | {p99_ms:.2f} ms | {n} |\n'
        appendix += '\nThe blueprint sets the rollout budget at 5 ms p99.\n'
    if gate:
        required = gate['required_streak']
        clock = gate.get('clock_mode', 'wall')
        appendix += f'\nConsecutive target passes with the {clock} clock\n\n'
        for case, streak in gate['streaks'].items():
            appendix += f'- {case.replace("_", " ")} · {streak}/{required}\n'
    return f"""# Guardian demo evidence

| Act | Verified result | Recording |
|---|---|---|
| 1. Maneuver validation | V9 rejected the oncoming-lane proposal. The shuttle stopped at {front:.2f} m. | `{act1['run_id']}` |
| 2. QNX privilege boundary | {policy[2]['detail']} Guardian channel grants were inspected on the booted secure guest. | `policy/` |
| 3. Fail-safe recovery | Bridge termination: brake command at {full_stop['T_brake_cmd'] * 1000:.0f} ms, standstill at {full_stop['T_stop']:.2f} s, followed by fresh approval and resumed motion. | `{recovery['run_id']}` |
| 3. Bridge hang | Brake command at {hang_stop['T_brake_cmd'] * 1000:.0f} ms and standstill at {hang_stop['T_stop']:.2f} s. | `{hang['run_id']}` |
{crossing_row.rstrip()}

The measurements are from the QNX guest on a Mac running QEMU TCG and one
virtual CPU. Act 2 combines inspection of the installed policy with a verified
scheduler denial. The demonstration uses scripted AI proposals.
{appendix.rstrip()}
"""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--act1', type=Path, required=True)
    parser.add_argument('--recovery', type=Path, required=True)
    parser.add_argument('--hang', type=Path, required=True)
    parser.add_argument('--crosswalk', type=Path)
    parser.add_argument('--recovery-matrix', type=Path)
    parser.add_argument('--maneuver-corpus', type=Path, action='append', default=[])
    parser.add_argument('--rollout-timings', type=Path)
    parser.add_argument('--release-gate', type=Path)
    parser.add_argument('--acceptance-summary', type=Path)
    parser.add_argument('--repeat-evidence', type=Path, action='append', default=[])
    parser.add_argument('--followup-run', type=Path, action='append', default=[],
                        help='archive a follow-up recording alongside the selected demo')
    parser.add_argument('--policy', type=Path, default=ROOT / 'results/spikes/demo-policy')
    parser.add_argument('--out', type=Path, default=ROOT / 'submission')
    args = parser.parse_args()
    demo_runs = (args.act1, args.recovery, args.hang)
    runs = demo_runs + ((args.crosswalk,) if args.crosswalk else ()) + tuple(args.maneuver_corpus)
    if args.recovery_matrix:
        rows = json.loads(args.recovery_matrix.read_text())
        if not rows or any(row['verdict'] != 'PASS' for row in rows):
            raise ValueError('The portfolio matrix must contain passing recordings')
        for row in rows:
            run_id = row['run_id']
            if Path(run_id).name != run_id:
                raise ValueError(f'Invalid matrix run ID: {run_id}')
            run = args.recovery_matrix.parent / run_id
            verdict = json.loads((run / 'verdicts.json').read_text())
            if verdict['verdict'] != 'PASS':
                raise ValueError(f'Matrix run is not a passing recording: {run_id}')
            if run not in runs:
                runs += (run,)
    runs = tuple(dict.fromkeys((*runs, *args.followup_run)))
    for run in runs:
        _, errors = verify(run)
        if errors:
            raise ValueError(f'{run.name}: ' + ', '.join(errors))
    act1, recovery, hang = (export(path) for path in demo_runs)
    if not all(run['verdict'].get('verdict') == 'PASS' for run in (act1, recovery, hang)):
        raise ValueError('Select passing recordings for the judge package')
    if not (act1['verdict']['mission']['complete'] and recovery['verdict']['recovery']['complete']
            and hang['manifest']['fault']['kind'] == 'ai_hang'):
        raise ValueError('Expected a completed route, a verified recovery and a bridge hang')
    runtime = ('gplant', 'gctl', 'gsup', 'gobs', 'gproxy')
    signatures = {tuple(run['manifest']['artifacts'][name]['sha256'] for name in runtime)
                  for run in (act1, recovery, hang)}
    if len(signatures) != 1:
        raise ValueError('The three demo recordings must use the same runtime build')
    crosswalk = export(args.crosswalk) if args.crosswalk else None
    if crosswalk:
        verdict = crosswalk['verdict']
        if (crosswalk['manifest']['scenario'] != 'crosswalk_approach'
                or verdict['verdict'] != 'PASS'
                or not verdict['mission']['complete']
                or not verdict['mission']['entered_reduced_mode']
                or not verdict['mission']['crossed_exit']):
            raise ValueError('Expected a passing crosswalk run with both mission checks')
    corpus = tuple(export(path) for path in args.maneuver_corpus)
    for run in corpus:
        if (run['manifest']['scenario'] != 'maneuver_validation'
                or run['verdict']['verdict'] != 'PASS'
                or not run['verdict']['mission']['complete']):
            raise ValueError(f'Expected a passing maneuver corpus: {run["run_id"]}')
    timing = {}
    if args.rollout_timings:
        with args.rollout_timings.open() as source:
            for row in csv.DictReader(source):
                if row['accepted'] != '1' or row['rule'] != '0':
                    raise ValueError('Rollout timing cases must be accepted')
                timing.setdefault(row['case'], []).append(int(row['ns']))
        expected_cases = {'act1_initial', 'act1_repeat', 'angled', 'slow'}
        if set(timing) != expected_cases or any(len(values) != 50 for values in timing.values()):
            raise ValueError('Expected 50 rollout timings for each of the four benchmark cases')
    gate_bytes = args.release_gate.read_bytes() if args.release_gate else None
    gate = json.loads(gate_bytes) if gate_bytes else None
    if gate:
        approved = {
            row['run_id'] for row in gate['trials'] if row['verdict'] == 'PASS'
        }
        if not all(run['run_id'] in approved for run in (act1, recovery, hang)):
            raise ValueError('Select all three demo recordings from the supplied release gate')
    policy = policy_evidence(args.policy)
    policy_checksum = (args.policy / 'boot.txt').read_text().splitlines()[-1].split()[:2]
    if any(run['manifest'].get('active_policy_cksum') != policy_checksum
           for run in (act1, recovery, hang)):
        raise ValueError('Policy readback differs from the policy used in the demo recordings')
    args.out.mkdir(parents=True, exist_ok=True)
    output = args.out
    (output / 'Scorecard.md').write_text(
        scorecard(act1, recovery, hang, policy, crosswalk, corpus, timing, gate))
    data = {'records': [portable_frames(run) for run in (act1, recovery, hang)], 'policy': policy}
    build_replay(ROOT / 'host/dashboard/dist', data, output / 'Guardian-Replay.html')
    shutil.copyfile(ROOT / 'docs/submission.md', output / 'Submission.md')
    if args.acceptance_summary:
        shutil.copyfile(args.acceptance_summary, output / 'Acceptance.md')
    with ZipFile(output / 'Guardian-Evidence.zip', 'w', ZIP_DEFLATED) as archive:
        archive.write(output / 'Scorecard.md', 'Scorecard.md')
        if args.recovery_matrix:
            archive.write(args.recovery_matrix, args.recovery_matrix.name)
        if args.rollout_timings:
            archive.write(args.rollout_timings, 'rollout-timings.csv')
        if gate_bytes:
            archive.writestr(args.release_gate.name, gate_bytes)
        if args.acceptance_summary:
            archive.write(output / 'Acceptance.md', 'Acceptance.md')
        for file in args.repeat_evidence:
            archive.write(file, f'acceptance/{file.name}')
        archive.writestr('README.txt',
                         'Capture streams are recorded at the target rate. The HTML replay uses a subset.\n'
                         'Manifests retain the original local artifact references. Vendor images and\n'
                         'compiled guest artifacts remain in the workspace and are not distributed.\n')
        for file in ('boot.txt', 'channels.txt', 'priority.txt'):
            archive.write(args.policy / file, f'policy/{file}')
        for file in ('ipc-priority.csv', 'priority-boundaries.txt', 'procnto.txt'):
            if (args.policy / file).is_file():
                archive.write(args.policy / file, f'policy/{file}')
        for run in runs:
            for file in ('manifest.json', 'source-hashes.json', 'verdicts.json',
                         'verdicts.rechecked.json', 'planner.jsonl', 'fault.jsonl',
                         'recorder.json', 'plant.bin', 'ctl.bin', 'ctl_rx0.bin',
                         'ctl_rx1.bin', 'decisions.bin', 'monitor.bin', 'plant_rx.bin'):
                if (run / file).is_file():
                    archive.write(run / file, f'{run.name}/{file}')
    print(output)


if __name__ == '__main__':
    main()
