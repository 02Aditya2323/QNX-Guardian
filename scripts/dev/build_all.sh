#!/usr/bin/env bash
# Cross-compile in the existing licensed OrbStack machine. Small source cache
# avoids rebuilding unchanged binaries and records the exact compile inputs.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
CONFIG="${1:-GD}"
case "$CONFIG" in
 GD|DEV|CG|CGUID|KR3) FLAGS='' ;;
 GDK|KR2|CGK) FLAGS='-DGDN_NO_APP_SENDER_CHECK' ;;
 KR1) FLAGS='-DGDN_SUP_PASSTHROUGH' ;;
 KR5A) FLAGS='-DGDN_NO_HB' ;;
 KR5B) FLAGS='-DGDN_IGNORE_DISCONNECT' ;;
 *) echo 'unknown configuration' >&2;exit 2 ;;
esac
mkdir -p "$ROOT/build/$CONFIG"
exec orb -m qnx bash "$ROOT/scripts/dev/build_linux.sh" "$CONFIG" "$FLAGS"
