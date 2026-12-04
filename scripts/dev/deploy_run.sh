#!/usr/bin/env bash
# Copies a locally-built binary to /data/ on the QNX guest and runs it.
# Usage: deploy_run.sh <local_binary> [-- args...]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BIN="${1:-}"
[[ -n "$BIN" && -f "$BIN" ]] || { echo "usage: $0 <local_binary> [-- args...]" >&2; exit 2; }
shift
if [[ "${1:-}" == "--" ]]; then shift; fi
ARGS=("$@")

NAME="$(basename "$BIN")"
REMOTE="/data/$NAME"

COMMON_OPTS=(-o StrictHostKeyChecking=accept-new -o UserKnownHostsFile="$HOME/.ssh/known_hosts_qnx" -o LogLevel=ERROR -i "$HOME/.ssh/id_ed25519")

echo "== scp $BIN -> root@localhost:$REMOTE =="
scp -P 2222 "${COMMON_OPTS[@]}" "$BIN" "root@localhost:$REMOTE"
ssh -p 2222 "${COMMON_OPTS[@]}" root@localhost "chmod +x '$REMOTE' && '$REMOTE' ${ARGS[*]-}"
