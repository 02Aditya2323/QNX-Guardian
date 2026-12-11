#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
CONFIG="$1"; FLAGS="$2"
source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null
cd "$ROOT"
COMMON=(target/common/libgdn_geom.c target/common/libgdn_dyn.c target/common/libgdn_ctl.c target/common/gdn_rollout.c)
HEADERS=(target/common/*.h target/common/libgdn/*.h)
CFLAGS=(-O3 -flto -fno-math-errno -Wall -Wextra -std=c11)
for name in gplant gctl gsup gobs gproxy faultctl gattack;do
 case "$name" in
  gplant) SRC=target/plant/gplant.c;EXTRA='' ;;
  gctl) SRC=target/ctl/gctl.c;EXTRA='' ;;
  gsup) SRC=target/sup/gsup.c;EXTRA='' ;;
  gobs) SRC=target/obs/gobs.c;EXTRA='-lsocket' ;;
  gproxy) SRC=target/proxy/gproxy.c;EXTRA='-lsocket' ;;
  faultctl) SRC=target/spikes/faultctl.c;EXTRA='' ;;
  gattack) SRC=target/attack/gattack.c;EXTRA='-lsecpol' ;;
 esac
 KEY="$( { printf '%s\n' "$FLAGS" "$EXTRA" qcc gcc_ntoaarch64le "${CFLAGS[@]}";sha256sum "$SRC" "${COMMON[@]}" "${HEADERS[@]}"; } | sha256sum | cut -d' ' -f1)"
 OUT="build/$CONFIG/$name"
 if [[ -f "$OUT" && -f "$OUT.key" && "$(cat "$OUT.key")" == "$KEY" ]];then echo "$CONFIG: $name unchanged";continue;fi
 echo "$CONFIG: building $name"
 qcc -Vgcc_ntoaarch64le "${CFLAGS[@]}" -I target/common $FLAGS -o "$OUT.new" "$SRC" "${COMMON[@]}" $EXTRA -lm
 mv "$OUT.new" "$OUT";printf '%s\n' "$KEY" > "$OUT.key"
done
printf '%s\n' "$FLAGS" > "build/$CONFIG/flags.txt"
