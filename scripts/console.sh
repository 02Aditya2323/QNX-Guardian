#!/usr/bin/env bash
# Start the live demo: secure QNX guest, telemetry relay, console director.
# Open http://127.0.0.1:8767 when it prints "ready". Ctrl-C stops relay and director;
# stop the guest with scripts/qemu/stop_qnx.sh.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
if ! pgrep -f 'qemu-system-aarch64' >/dev/null; then
  GDN_IMAGE="$ROOT/image/secure" nohup bash scripts/qemu/run_qnx.sh > image/.qemu-console.log 2>&1 &
fi
bash scripts/qemu/wait_target.sh
[ -d host/dashboard/dist ] || (cd host/dashboard && npm run build)
bash scripts/dev/build_all.sh GD && bash scripts/deploy.sh GD llm_overtake
pkill -f host/relay/udp_to_ws.py 2>/dev/null || true
pkill -f host/director/server.py 2>/dev/null || true
.venv/bin/python host/relay/udp_to_ws.py & R=$!
.venv/bin/python host/director/server.py & D=$!
trap 'kill $R $D 2>/dev/null' EXIT
echo "ready: http://127.0.0.1:8767"
wait
