#!/usr/bin/env bash
# Read the booted policy and measure scheduling privileges on the QNX guest.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT="results/spikes/demo-policy"
mkdir -p "$OUT" build
SSH=(bash scripts/qemu/ssh_target.sh)
"${SSH[@]}" 'cat /proc/boot/guardian-image; secpol -Q; cksum /proc/boot/secpol.bin' > "$OUT/boot.txt"
rg -q '^secure$' "$OUT/boot.txt"
rg -q '\(immutable\)' "$OUT/boot.txt"
read -r actual_hash actual_size _ < <(tail -n 1 "$OUT/boot.txt")
read -r expected_hash expected_size _ < <(cksum image/secure/policy.bin)
[[ "$actual_hash $actual_size" == "$expected_hash $expected_size" ]]
"${SSH[@]}" 'for type in ai_t sup_t ctrl_t; do echo "$type"; secpol -f connect -t "$type"; done' > "$OUT/channels.txt"
{
    rg 'CONFIG_PATH=.* procnto' image/secure/ifs.build
    "${SSH[@]}" 'pidin -p 1 arguments'
} > "$OUT/procnto.txt"
orb -m qnx bash -c '
    source ~/qnx800/qnxsdp-env.sh >/dev/null
    cd "$1"
    qcc -Vgcc_ntoaarch64le -O2 -Wall -Wextra -o build/prio_demo target/spikes/prio_probe.c
    qcc -Vgcc_ntoaarch64le -O2 -Wall -Wextra -Werror -o build/ipc_priority_probe target/spikes/ipc_priority_probe.c
' bash "$PWD"
scp -q -P 2222 -i "$HOME/.ssh/id_ed25519" -o BatchMode=yes -o ConnectTimeout=8 \
    -o UserKnownHostsFile="$HOME/.ssh/known_hosts_qnx" \
    build/prio_demo build/ipc_priority_probe root@localhost:/data/guardian/
"${SSH[@]}" 'on -T ai_t -u 710:760 /data/guardian/prio_demo' > "$OUT/priority.txt"
"${SSH[@]}" 'on -T ai_t -u 710:760 /data/guardian/ipc_priority_probe' > "$OUT/ipc-priority.csv"
"${SSH[@]}" '
    set -e
    for spec in ai_t:710:760 sup_t:703:750 ctrl_t:702:750 obs_t:705:750 plant_t:701:750; do
        type=${spec%%:*}
        id=${spec#*:}
        trial=1
        while [ "$trial" -le 20 ]; do
            echo "role=$type trial=$trial"
            on -T "$type" -u "$id" /data/guardian/prio_demo
            trial=$((trial + 1))
        done
    done
' > "$OUT/priority-boundaries.txt"
.venv/bin/python - "$OUT/priority-boundaries.txt" <<'PY'
from pathlib import Path
import re
import sys

path = Path(sys.argv[1])
roles = {
    'ai_t': (710, 760, 63),
    'sup_t': (703, 750, 85),
    'ctrl_t': (702, 750, 90),
    'obs_t': (705, 750, 70),
    'plant_t': (701, 750, 200),
}
blocks = re.split(r'^role=(\w+) trial=(\d+)\n', path.read_text(), flags=re.M)
verified = set()
for role, trial, block in zip(blocks[1::3], blocks[2::3], blocks[3::3]):
    uid, gid, cap = roles[role]
    if (not block.startswith(f'uid={uid} gid={gid} sched_max={cap}\n')
            or f'requested={cap} rc=0 get_rc=0 achieved={cap} ' not in block
            or f'requested={cap + 1} rc=1 get_rc=0 achieved={cap} ' not in block):
        raise SystemExit(f'Unexpected priority ceiling for {role}, trial {trial}')
    if role == 'ai_t' and 'requested=62 rc=0 get_rc=0 achieved=62 ' not in block:
        raise SystemExit(f'AI priority 62 failed, trial {trial}')
    if (role, int(trial)) in verified:
        raise SystemExit(f'Duplicate priority trial for {role}, trial {trial}')
    verified.add((role, int(trial)))
if verified != {(role, trial) for role in roles for trial in range(1, 21)}:
    raise SystemExit('Missing priority trials')
print(f'Verified {len(verified)} priority sweeps across {len(roles)} roles')
PY
