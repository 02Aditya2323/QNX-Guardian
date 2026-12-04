#!/usr/bin/env bash
# Deploy one build/<CONFIG>/ tree + launcher to the QNX guest under /data/guardian/<CONFIG>/.
# Also copies the launcher to /data/guardian/launch.sh.
# Usage: deploy.sh [CONFIG]      # CONFIG defaults to GD
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CONFIG="${1:-GD}"
LOCAL="$ROOT/build/$CONFIG"
REMOTE="/data/guardian/$CONFIG"

[[ -d "$LOCAL" ]] || { echo "no $LOCAL; build it first (scripts/dev/build_all.sh $CONFIG)" >&2; exit 2; }

OPTS=(-o StrictHostKeyChecking=accept-new -o UserKnownHostsFile="$HOME/.ssh/known_hosts_qnx" -o LogLevel=ERROR -i "$HOME/.ssh/id_ed25519")

echo "== mkdir $REMOTE =="
ssh -p 2222 "${OPTS[@]}" root@localhost "mkdir -p '$REMOTE' /data/guardian"

echo "== scp $LOCAL/* -> $REMOTE/ =="
scp -P 2222 "${OPTS[@]}" "$LOCAL"/* "root@localhost:$REMOTE/"
scp -P 2222 "${OPTS[@]}" "$ROOT/scripts/launch.sh" "root@localhost:/data/guardian/launch.sh"
ssh -p 2222 "${OPTS[@]}" root@localhost "chmod +x '$REMOTE'/* /data/guardian/launch.sh && ls -la '$REMOTE'"
