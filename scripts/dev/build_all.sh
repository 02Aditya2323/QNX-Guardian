#!/usr/bin/env bash
# Cross-compile every target binary into build/<CONFIG>/.
# Usage: build_all.sh [CONFIG]      # CONFIG defaults to GD
#
# CONFIG flags:
#   GD    (none)
#   GDK   -DGDN_NO_APP_SENDER_CHECK
#   KR1   -DGDN_SUP_PASSTHROUGH
#   KR5A  -DGDN_NO_HB
#   KR5B  -DGDN_IGNORE_DISCONNECT
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
CONFIG="${1:-GD}"
OUTDIR="$ROOT/build/$CONFIG"

case "$CONFIG" in
  GD)    CFG_FLAGS="" ;;
  GDK)   CFG_FLAGS="-DGDN_NO_APP_SENDER_CHECK" ;;
  KR1)   CFG_FLAGS="-DGDN_SUP_PASSTHROUGH" ;;
  KR5A)  CFG_FLAGS="-DGDN_NO_HB" ;;
  KR5B)  CFG_FLAGS="-DGDN_IGNORE_DISCONNECT" ;;
  *) echo "unknown CONFIG=$CONFIG" >&2; exit 2 ;;
esac

mkdir -p "$OUTDIR"

COMMON="target/common/libgdn_geom.c target/common/libgdn_dyn.c target/common/libgdn_ctl.c"

compile_one() {
  local name="$1" src="$2" extra="${3:-}"
  echo "== $CONFIG: building $name =="
  orb -m qnx bash -lc "
    source ~/qnx800/qnxsdp-env.sh &&
    cd '$ROOT' &&
    qcc -Vgcc_ntoaarch64le -O2 -Wall -Wextra -std=c11 \
        -I target/common \
        $CFG_FLAGS \
        -o 'build/$CONFIG/$name' \
        $src $COMMON $extra -lm
  "
}

compile_one gplant  target/plant/gplant.c
compile_one gctl    target/ctl/gctl.c
compile_one gsup    target/sup/gsup.c
compile_one gobs    target/obs/gobs.c       "-lsocket"
compile_one gproxy  target/proxy/gproxy.c   "-lsocket"
compile_one gattack target/attack/gattack.c

echo "== Done. Binaries in $OUTDIR: =="
ls -la "$OUTDIR"
