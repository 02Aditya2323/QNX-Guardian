#!/bin/sh
# Runs on QNX. DEV is explicitly unsecured; GD requires a secure boot image.
set -eu
CONFIG="${1:-GD}"
SCENARIO="${SCENARIO:-act1_overtake}"
BINDIR="/data/guardian/$CONFIG"
LOGDIR=/var/log/gdn
case "$CONFIG" in
 GD|GDK|KR1|KR2|KR3|KR5A|KR5B)
  [ "$(tr -d "[:space:]" < /proc/boot/guardian-image 2>/dev/null || true)" = secure ] || { echo 'GD/knockouts require the secure image; use DEV for debugging' >&2; exit 2; }
  TYPED=1 ;;
 CG|CGUID|CGK)
  [ "$(tr -d "[:space:]" < /proc/boot/guardian-image 2>/dev/null || true)" = nopolicy ] || { echo 'CG requires the no-policy image' >&2; exit 2; };TYPED=0 ;;
 DEV) TYPED=0 ;;
 *) echo 'unknown configuration' >&2; exit 2 ;;
esac
[ -d "$BINDIR" ] && [ -f "/data/guardian/scenarios/$SCENARIO.cfg" ] || { echo 'deploy binaries and scenario first' >&2; exit 2; }
start() {
 name="$1"; type="$2"; uid="$3"; shift 3
 if [ "$TYPED" -eq 1 ]; then
  on -T "$type" -u "$uid:750" "$@" >"$LOGDIR/$name.out" 2>"$LOGDIR/$name.err" &
 elif [ "$CONFIG" = CGUID ] && [ "$name" = gproxy ]; then
  on -u 710:760 "$@" >"$LOGDIR/$name.out" 2>"$LOGDIR/$name.err" &
 else
  "$@" >"$LOGDIR/$name.out" 2>"$LOGDIR/$name.err" &
 fi
 echo $! >"$LOGDIR/$name.pid"
}
ready() {
 name="$1"; count=0
 while [ "$count" -lt 100 ]; do
  if grep -q 'ready' "$LOGDIR/$name.err"; then return; fi
  if ! kill -0 "$(cat "$LOGDIR/$name.pid")" 2>/dev/null; then cat "$LOGDIR/$name.err" >&2;exit 1;fi
  sleep 0.1;count=$((count+1))
 done
 cat "$LOGDIR/$name.err" >&2;echo "$name readiness timeout" >&2;exit 1
}
# Resource caps for the untrusted AI identity (uid 710). Bounds a fork bomb
# (a10) and a memory grab (a11) so a compromised planner cannot exhaust the
# box. Inherited by every child of this shell, so it is applied in the
# subshell that launches the AI only. Values: 64 processes, 256 MB address
# space. ulimit is best-effort; a shell without a given option is tolerated.
ai_limits() {
 ulimit -u 64 2>/dev/null || true       # RLIMIT_NPROC
 ulimit -v 262144 2>/dev/null || true   # RLIMIT_AS, KB (256 MB)
}
start_bridge() {
 # AI gid is intentionally different from the evidence readers.
 if [ "$TYPED" -eq 1 ]; then
  ( ai_limits; exec on -T ai_t -u 710:760 "$BINDIR/gproxy" ) >"$LOGDIR/gproxy.out" 2>"$LOGDIR/gproxy.err" &
  echo $! >"$LOGDIR/gproxy.pid"
 else
  start gproxy ai_t 710 "$BINDIR/gproxy"
 fi
 ready gproxy
}
if [ "${2:-}" = restart-bridge ]; then
 [ "$CONFIG" = GD ] || exit 2
 old_pid="$(cat "$LOGDIR/gproxy.pid")"
 if kill -0 "$old_pid" 2>/dev/null; then
  echo 'bridge is still running' >&2
  exit 1
 fi
 mv "$LOGDIR/gproxy.err" "$LOGDIR/gproxy-before-restart.err"
 mv "$LOGDIR/gproxy.out" "$LOGDIR/gproxy-before-restart.out"
 start_bridge
 cat "$LOGDIR/gproxy.pid"
 exit 0
fi
for p in gproxy gsup gctl gplant; do slay -f -s SIGKILL "$p" >/dev/null 2>&1 || true; done
slay -f -s SIGTERM gobs >/dev/null 2>&1 || true
sleep 0.3
slay -f -s SIGKILL gobs >/dev/null 2>&1 || true
rm -f /dev/shmem/gdn_plant /dev/shmem/gdn_log_* /var/log/gdn/*.bin /var/log/gdn/*.err /var/log/gdn/*.out /var/log/gdn/*.pid /var/log/gdn/recorder.json
mkdir -p "$LOGDIR"
chown 705:750 "$LOGDIR"
chmod 0775 "$LOGDIR"
GDN_PLANT_SCENARIO="$SCENARIO";export GDN_PLANT_SCENARIO
start gplant plant_t 701 "$BINDIR/gplant";ready gplant
start gctl ctrl_t 702 "$BINDIR/gctl";ready gctl
start gsup sup_t 703 "$BINDIR/gsup";ready gsup
start gobs obs_t 705 "$BINDIR/gobs";ready gobs
start_bridge
pidin ar | grep /data/guardian || true
echo "[launch] config=$CONFIG scenario=$SCENARIO ready"
