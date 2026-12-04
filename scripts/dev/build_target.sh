#!/usr/bin/env bash
# Cross-compiles a C source for QNX aarch64 via the OrbStack 'qnx' VM.
# Usage: build_target.sh <src.c|src.cpp> -o <build/path/out>
#   extra qcc flags after -- are forwarded.
# Reason for orb: SDP 8.0 only ships x86_64 Linux host tools; running via
# `orb -m qnx` puts us in the amd64 Ubuntu VM that already sourced qnxsdp-env.sh.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"

SRC=""
OUT=""
EXTRA=()
while [[ $# -gt 0 ]]; do
  case "$1" in
    -o) OUT="$2"; shift 2 ;;
    --) shift; EXTRA+=("$@"); break ;;
    *)  SRC="$1"; shift ;;
  esac
done

if [[ -z "$SRC" || -z "$OUT" ]]; then
  echo "usage: $0 <src.c|.cpp> -o <build/path/out> [-- extra qcc flags]" >&2
  exit 2
fi
[[ -f "$SRC" ]] || { echo "source not found: $SRC" >&2; exit 1; }

mkdir -p "$(dirname "$OUT")"

# Pick qcc vs q++ by extension.
case "$SRC" in
  *.cpp|*.cc|*.cxx) DRIVER=q++;  VARIANT="gcc_ntoaarch64le_cxx" ;;
  *)                DRIVER=qcc;  VARIANT="gcc_ntoaarch64le" ;;
esac

# Repo path inside the VM (OrbStack maps the macOS home at the same absolute path).
echo "== building $SRC -> $OUT ($DRIVER -V$VARIANT) =="
orb -m qnx bash -lc "source ~/qnx800/qnxsdp-env.sh && cd '$ROOT' && $DRIVER -V$VARIANT -O2 -Wall -Wextra -o '$OUT' '$SRC' ${EXTRA[*]-}"
file "$OUT" || true
