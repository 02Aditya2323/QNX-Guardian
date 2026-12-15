#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CONFIG="${1:-GD}"
SCENARIO="${2:-act1_overtake}"
[[ "$CONFIG" =~ ^(GD|GDK|KR1|KR2|KR3|KR5A|KR5B|CG|CGUID|CGK|DEV)$ ]] || exit 2
LOCAL="$ROOT/build/$CONFIG"
[[ -d "$LOCAL" ]] || { echo "build $CONFIG first" >&2;exit 2; }
"$ROOT/.venv/bin/python" "$ROOT/host/scenario.py" "$SCENARIO" --out "$ROOT/build/$SCENARIO.cfg"
OPTS=(-o BatchMode=yes -o ConnectTimeout=8 -o StrictHostKeyChecking=accept-new -o UserKnownHostsFile="$HOME/.ssh/known_hosts_qnx" -o LogLevel=ERROR -i "$HOME/.ssh/id_ed25519")
REMOTE="/data/guardian/$CONFIG"
# Stage under new names: QNX refuses to overwrite an executing ELF.
# Old run logs share /data; an aborted run leaves them behind and fills the disk.
bash "$ROOT/scripts/qemu/ssh_target.sh" "rm -rf '$REMOTE.stage'; rm -f /var/log/gdn/*.bin /var/log/gdn/recorder.json; sync; mkdir -p '$REMOTE.stage' /data/guardian/scenarios"
scp -q -P 2222 "${OPTS[@]}" "$LOCAL"/gplant "$LOCAL"/gctl "$LOCAL"/gsup "$LOCAL"/gobs "$LOCAL"/gproxy "$LOCAL"/faultctl "root@localhost:$REMOTE.stage/"
# gattack is the hacked-AI harness (a1-a18); deploy it when present.
[[ -f "$LOCAL/gattack" ]] && scp -q -P 2222 "${OPTS[@]}" "$LOCAL"/gattack "root@localhost:$REMOTE.stage/"
scp -q -P 2222 "${OPTS[@]}" "$ROOT/build/$SCENARIO.cfg" "root@localhost:/data/guardian/scenarios/"
scp -q -P 2222 "${OPTS[@]}" "$ROOT/scripts/launch.sh" root@localhost:/data/guardian/launch.sh
bash "$ROOT/scripts/qemu/ssh_target.sh" "for p in gproxy gsup gctl gplant;do slay -f -s SIGKILL \"\$p\" >/dev/null 2>&1 || true;done;slay -f -s SIGTERM gobs >/dev/null 2>&1 || true;sleep 0.2;rm -rf '$REMOTE';mv '$REMOTE.stage' '$REMOTE';chmod +x '$REMOTE'/* /data/guardian/launch.sh"
