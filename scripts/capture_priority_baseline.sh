#!/usr/bin/env bash
# Isolated scheduler comparison on the no-policy guest. Runs only the self probe.
set -euo pipefail
cd "$(dirname "$0")/.."
out=results/spikes
mkdir -p "$out"
GDN_QNX_KNOWN_HOSTS="$PWD/image/nopolicy/known_hosts"
SSH=(ssh -p 2222 -i "$HOME/.ssh/id_ed25519" -o BatchMode=yes -o ConnectTimeout=3
     -o StrictHostKeyChecking=accept-new -o "UserKnownHostsFile=$GDN_QNX_KNOWN_HOSTS"
     root@localhost)
ready=false
for attempt in {1..20}; do
    if "${SSH[@]}" 'test "$(cat /proc/boot/guardian-image)" = nopolicy' 2>/dev/null; then
        ready=true
        break
    fi
    sleep 1
done
"$ready"
"${SSH[@]}" 'test "$(cat /proc/boot/guardian-image)" = nopolicy; mkdir -p /data/guardian'
scp -q -P 2222 -i "$HOME/.ssh/id_ed25519" -o BatchMode=yes -o ConnectTimeout=8 \
    -o UserKnownHostsFile="$GDN_QNX_KNOWN_HOSTS" \
    build/prio_demo root@localhost:/data/guardian/
{
    rg 'CONFIG_PATH=.* procnto' image/nopolicy/ifs.build
    "${SSH[@]}" 'cat /proc/boot/guardian-image; secpol -Q; pidin -p 1 arguments'
    "${SSH[@]}" '
        trial=1
        while [ "$trial" -le 20 ]; do
            echo "role=uid710 trial=$trial"
            on -u 710:760 /data/guardian/prio_demo || exit $?
            echo "role=root trial=$trial"
            /data/guardian/prio_demo || exit $?
            trial=$((trial + 1))
        done
    '
} >"$out/priority-nopolicy.txt"
