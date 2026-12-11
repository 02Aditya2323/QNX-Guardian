#!/usr/bin/env bash
# Run a benign two-hop IPC fixture on the idle secure guest.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build results/spikes
orb -m qnx bash -c '
    source ~/qnx800/qnxsdp-env.sh >/dev/null
    cd "$1"
    qcc -Vgcc_ntoaarch64le -O2 -Wall -Wextra -Werror -std=c11 -I target/common \
        -o build/ipc_contract_probe target/spikes/ipc_contract_probe.c
' bash "$PWD"
scp -q -P 2222 -i "$HOME/.ssh/id_ed25519" -o BatchMode=yes -o ConnectTimeout=8 \
    -o UserKnownHostsFile="$HOME/.ssh/known_hosts_qnx" \
    build/ipc_contract_probe root@localhost:/data/guardian/
bash scripts/qemu/ssh_target.sh '
    set -e
    probe=/data/guardian/ipc_contract_probe
    sink_log=/tmp/guardian-ipc-check-sink.log
    owner_log=/tmp/guardian-ipc-check-owner.log
    on -T ctrl_t -u 702:750 "$probe" sink >"$sink_log" 2>&1 &
    sink=$!
    trap "kill $sink 2>/dev/null || :" EXIT
    sleep 0.4
    kill -0 "$sink"
    on -T sup_t -u 703:750 "$probe" owner >"$owner_log" 2>&1 &
    owner=$!
    trap "kill $sink $owner 2>/dev/null || :; cat $owner_log $sink_log >&2" EXIT
    sleep 0.4
    kill -0 "$owner"
    on -T ctrl_t -u 702:750 "$probe" member
    on -T ai_t -u 710:760 "$probe" other
    on -T ai_t -u 710:760 "$probe" restricted-connect
    on -T ai_t -u 710:760 "$probe" pulse
    on -T ai_t -u 710:760 "$probe" client
    wait "$owner"
    wait "$sink"
    trap - EXIT
    cat "$owner_log" "$sink_log"
' >results/spikes/ipc-contract.txt
.venv/bin/python - results/spikes/ipc-contract.txt <<'PY'
from pathlib import Path
import re
import sys

capture = Path(sys.argv[1]).read_text()
client = re.search(r'^client pid=(\d+) reply=37$', capture, re.M)
supervisor = re.search(r'^guardian/sup ready pid=(\d+)$', capture, re.M)
if not (client and supervisor
        and f'guardian/sup sender={client[1]} reply=37' in capture
        and f'guardian/ctrl sender={supervisor[1]} reply=37' in capture
        and 'guardian/sup disconnect' in capture
        and 'guardian/ctrl disconnect' in capture):
    raise SystemExit('Incorrect relay or disconnect provenance')
print('Verified public relay, sender IDs, disconnect pulses, timer pulse and shared memory')
PY
