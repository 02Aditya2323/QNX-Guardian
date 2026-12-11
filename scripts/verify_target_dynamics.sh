#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=results/spikes
mkdir -p build "$out"
orb -m qnx bash -c '
    source ~/qnx800/qnxsdp-env.sh >/dev/null
    cd "$1"
    qcc -Vgcc_ntoaarch64le -O3 -flto -fno-math-errno -Wall -Wextra -Werror -std=c11 \
        -I target/common -o build/dynamics_probe target/spikes/dynamics_probe.c \
        target/common/libgdn_dyn.c -lm
' bash "$PWD"
scp -q -P 2222 -i "$HOME/.ssh/id_ed25519" -o BatchMode=yes -o ConnectTimeout=8 \
    -o UserKnownHostsFile="$HOME/.ssh/known_hosts_qnx" \
    build/dynamics_probe root@localhost:/data/guardian/
bash scripts/qemu/ssh_target.sh 'on -p 20 /data/guardian/dynamics_probe' >"$out/dynamics-target.csv"
.venv/bin/python - "$out" <<'PY'
import csv
import json
import math
from pathlib import Path
import sys

from host.refmodel.bicycle import State, simulate

out = Path(sys.argv[1])
cases = {'T1': (0, 0, 10, .01), 'T2': (.1, 0, 5, .05), 'T3': (0, -5, 5, .1)}
with (out / 'dynamics-target.csv').open() as source:
    results = {row['case']: row for row in csv.DictReader(source)}
if results.keys() != cases.keys():
    raise SystemExit('The target did not report all three motion cases')
checks = {}
for case, (steer, accel, duration, tolerance) in cases.items():
    ref = simulate(State(v=8.33), steer, accel, duration)
    row = results[case]
    delta = math.hypot(float(row['x']) - ref.x, float(row['y']) - ref.y)
    stopped = not accel or float(row['speed']) == ref.v == 0
    checks[case] = dict(error_m=delta, tolerance_m=tolerance, passed=delta <= tolerance and stopped)
report = json.dumps(checks, indent=2)
(out / 'dynamics-target.json').write_text(report + '\n')
print(report)
raise SystemExit(not all(case['passed'] for case in checks.values()))
PY
