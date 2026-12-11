#!/usr/bin/env bash
# Build only the test helper. The five secure runtime binaries stay frozen.
set -euo pipefail
cd "$(dirname "$0")/.."
orb -m qnx bash -c '
    source ~/qnx800/qnxsdp-env.sh >/dev/null
    cd "$1"
    mkdir -p build
    qcc -Vgcc_ntoaarch64le -O2 -Wall -Wextra -Werror -std=c11 -I target/common \
        -o build/faultctl-scheduled target/spikes/faultctl.c
' bash "$PWD"
scp -q -P 2222 -i "$HOME/.ssh/id_ed25519" -o BatchMode=yes -o ConnectTimeout=8 \
    -o UserKnownHostsFile="$HOME/.ssh/known_hosts_qnx" \
    build/faultctl-scheduled root@localhost:/data/guardian/
exec .venv/bin/python scripts/repeat_crosswalk.py --guest-timed "$@"
