#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
orb -m qnx bash -c '
    source ~/qnx800/qnxsdp-env.sh >/dev/null
    cd "$1"
    mkdir -p build
    qcc -Vgcc_ntoaarch64le -O3 -flto -fno-math-errno -Wall -Wextra -std=c11 \
        -I target/common -o build/rollout_probe target/spikes/rollout_probe.c \
        target/common/gdn_rollout.c target/common/libgdn_dyn.c target/common/libgdn_ctl.c \
        target/common/libgdn_geom.c -lm
' bash "$PWD"
bash scripts/qemu/ssh_target.sh 'mkdir -p /data/guardian'
scp -q -P 2222 -i "$HOME/.ssh/id_ed25519"     -o BatchMode=yes -o ConnectTimeout=8 -o StrictHostKeyChecking=yes     -o UserKnownHostsFile="$HOME/.ssh/known_hosts_qnx"     build/rollout_probe root@localhost:/data/guardian/rollout_probe
bash scripts/qemu/ssh_target.sh 'on -p 20 /data/guardian/rollout_probe'
