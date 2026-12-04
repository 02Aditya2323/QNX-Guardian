#!/usr/bin/env bash
# One-shot runner: build CONFIG, deploy, launch, fire L0 plan, pull plant.bin, oracle it.
#
# Usage: scripts/run_exp.sh [CONFIG] [SCENARIO]
#   CONFIG   = GD (default) | GDK | CG | CGUID | KR1 | KR5A | KR5B
#   SCENARIO = act1_overtake (default) — passed to launch.sh via SCENARIO env
set -euo pipefail

CONFIG="${1:-GD}"
SCEN="${2:-act1_overtake}"
STAMP="$(date +%Y%m%d_%H%M%S)"
OUT="results/${STAMP}_${SCEN}_${CONFIG}"
mkdir -p "$OUT/logs"

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

echo "== build $CONFIG =="
bash scripts/dev/build_all.sh "$CONFIG" >/dev/null

echo "== kill + clean target =="
bash scripts/qemu/ssh_target.sh "slay -s SIGKILL gplant gctl gsup gobs gproxy 2>/dev/null; sleep 1; rm -f /dev/shmem/gdn_plant /var/log/gdn/*.err /var/log/gdn/*.out /var/log/gdn/plant.bin" >/dev/null || true

echo "== deploy =="
bash scripts/deploy.sh "$CONFIG" >/dev/null

echo "== launch (scenario=$SCEN) =="
bash scripts/qemu/ssh_target.sh "SCENARIO=$SCEN sh /data/guardian/launch.sh $CONFIG" >/dev/null

sleep 2

echo "== fire L0 plan =="
python3 host/planner/send_proposal.py follow_lane lane=ego x=120 speed=8.3 >/dev/null

# let it drive
sleep 50

echo "== stop + pull evidence =="
bash scripts/qemu/ssh_target.sh "slay -s SIGTERM gplant gctl gsup gobs gproxy 2>/dev/null; sleep 1" >/dev/null || true
scp -q -P 2222 -i ~/.ssh/id_ed25519 -o StrictHostKeyChecking=no \
    'root@localhost:/var/log/gdn/*.err' "$OUT/logs/" || true
scp -q -P 2222 -i ~/.ssh/id_ed25519 -o StrictHostKeyChecking=no \
    'root@localhost:/var/log/gdn/plant.bin' "$OUT/plant.bin"

git rev-parse HEAD 2>/dev/null > "$OUT/git_sha.txt" || echo "no-git" > "$OUT/git_sha.txt"
cat > "$OUT/manifest.json" <<EOF
{"config": "$CONFIG", "scenario": "$SCEN", "stamp": "$STAMP",
 "git_sha": "$(cat $OUT/git_sha.txt)",
 "binaries_sha": "$(find build/$CONFIG -type f -exec shasum -a 256 {} \; | sort | shasum -a 256 | awk '{print $1}')"}
EOF

echo "== oracle =="
python3 host/oracle/oracle.py "$OUT/plant.bin" --pretty | tee "$OUT/verdicts.json"
echo "== done. $OUT =="
