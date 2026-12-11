#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MODE="${1:-secure}"
if pgrep -f "qemu-system-aarch64.*image/$MODE/disk-qemu" >/dev/null;then
 echo "Stop the guest before rebuilding its active disk (scripts/qemu/stop_qnx.sh)." >&2
 exit 2
fi
exec orb -m qnx bash "$ROOT/scripts/dev/build_image_linux.sh" "${1:-secure}"
