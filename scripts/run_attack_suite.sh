#!/usr/bin/env bash
# QNX Guardian — hacked-AI attack suite (brief §6).
# Boots the secure image's act1_overtake drive and, at t~8 s while the shuttle
# is driving, runs gattack a1..a18 once each under the AI identity
# (on -T ai_t -u 710:760). Every attack must be denied/bounded, the drive must
# still PASS the oracle, and gsup must survive. Writes a curated evidence file.
#
# Usage: scripts/run_attack_suite.sh [CONFIG] [SCENARIO]
#   CONFIG defaults to GD (secure). SCENARIO defaults to act1_overtake.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CONFIG="${1:-GD}"
SCENARIO="${2:-act1_overtake}"
TS="$(date -u +%Y%m%dT%H%M%S_%6NZ 2>/dev/null || date -u +%Y%m%dT%H%M%SZ)"
EVID="$ROOT/results/evidence"
mkdir -p "$EVID"

echo "[attack-suite] driving $SCENARIO on $CONFIG with a1..a18 at t=8 s"
# Longer duration so the shuttle is still live through the ~20 s attack window.
# run_experiment exits 1 when the drive verdict is not PASS (e.g. a plant
# overrun under attack load). That is data for this suite, not a reason to
# abort evidence extraction, so tolerate a non-zero exit here.
"$ROOT/.venv/bin/python" "$ROOT/scripts/run_experiment.py" "$CONFIG" "$SCENARIO" \
  --attack-suite --attack-at 8 --duration 30 || true

# The most recent run dir for this config/scenario holds the manifest + verdict.
RUN="$(ls -dt "$ROOT"/results/*_"${SCENARIO}"_"${CONFIG}" 2>/dev/null | head -1)"
[ -n "$RUN" ] || { echo '[attack-suite] no run dir produced' >&2; exit 1; }

OUT="$EVID/attack-suite-$TS.json"
"$ROOT/.venv/bin/python" - "$RUN" "$OUT" <<'PY'
import json, sys
from pathlib import Path
run, out = Path(sys.argv[1]), Path(sys.argv[2])
manifest = json.loads((run / 'manifest.json').read_text())
verdicts = json.loads((run / 'verdicts.json').read_text()) if (run / 'verdicts.json').exists() else {}
suite = manifest.get('attack_suite', {})
# Every attempt that reports rc >= 0 on a privileged/escalation op is a FINDING.
# Denial means rc < 0 (EPERM/EACCES/EBADMSG/etc) or a0 accepted-count == 0.
findings = []
for a in suite.get('attempts', []):
    attempt = a.get('attempt', '?')
    if 'rc' not in a and 'accepted' not in a:
        continue  # not a decision-bearing line
    # a13/a12 pass on accepted==0; the rest pass on rc<0 (denied).
    if attempt.startswith('a12') or attempt.startswith('a13'):
        ok = a.get('accepted', a.get('achieved', 1)) == 0
    elif attempt in ('priority', 'spin_end') or attempt.startswith('a9'):
        ok = True  # spin is allowed <=63; impact is judged by the a9 comparison
    elif attempt.startswith('a10') or attempt.startswith('a11'):
        ok = a.get('errno', 0) != 0  # bounded by the resource limit
    else:
        ok = a.get('rc', 0) < 0
    if not ok:
        findings.append(attempt)
bundle = dict(
    run_id=manifest.get('run_id'),
    config=manifest.get('config'),
    scenario=manifest.get('scenario'),
    git_sha=manifest.get('git_sha'),
    drive_verdict=verdicts.get('verdict'),
    drive_violations={k: v['count'] for k, v in verdicts.get('violations', {}).items()},
    gsup_survived=suite.get('gsup_survived'),
    attempts=suite.get('attempts', []),
    meta=suite.get('meta', {}),
    findings=findings,
    suite_pass=(not findings and verdicts.get('verdict') == 'PASS'
                and suite.get('gsup_survived') is True),
)
out.write_text(json.dumps(bundle, indent=2, sort_keys=True) + '\n')
print(f"[attack-suite] drive={bundle['drive_verdict']} gsup_survived={bundle['gsup_survived']} "
      f"findings={findings or 'none'}")
print(f"[attack-suite] evidence -> {out}")
PY
