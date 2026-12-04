#!/usr/bin/env bash
# Stops the QEMU guest started by run_qnx.sh (uses the -pidfile).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
PIDFILE="$ROOT/image/.qemu.pid"

if [[ ! -f "$PIDFILE" ]]; then
  echo "no pidfile; nothing to stop"
  exit 0
fi

PID="$(cat "$PIDFILE")"
if kill -0 "$PID" 2>/dev/null; then
  echo "sending SIGTERM to qemu pid $PID"
  kill "$PID"
  for _ in $(seq 1 30); do
    kill -0 "$PID" 2>/dev/null || break
    sleep 0.2
  done
  if kill -0 "$PID" 2>/dev/null; then
    echo "still alive; SIGKILL"
    kill -9 "$PID" || true
  fi
fi
rm -f "$PIDFILE"
echo "stopped"
