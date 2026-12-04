#!/bin/sh
# Launcher for the Guardian TCB. Runs *on the QNX target*.
#
# Usage: launch.sh [CONFIG]      # CONFIG = GD | GDK | KR1 | KR5A | KR5B | CG | CGUID
#   GD*/KR* use the binaries in /data/guardian/<CONFIG>/ and are typed per §11
#   CG      runs everything as root from /data/guardian/CG/ (flat privilege)
#   CGUID   like CG, but gproxy runs as uid 710 (non-root AI, no policy)
#
# Each process is started in the background. Returns once all PIDs are up.
# The gplant/gctl/gsup set their own thread priorities (200/90/85).
# gobs (70) and gproxy (20) are started under `on -p` so their main thread
# begins at the right priority.
#
# Scenario is selected via $SCENARIO (default act1_overtake). It is passed
# through to gplant via GDN_PLANT_SCENARIO.

CONFIG="${1:-GD}"
SCENARIO="${SCENARIO:-act1_overtake}"
BINDIR="/data/guardian/$CONFIG"
LOGDIR="/var/log/gdn"
mkdir -p "$LOGDIR"

case "$CONFIG" in
  GD|GDK|KR1|KR5A|KR5B)  TYPED=1 ;;
  CG|CGUID)              TYPED=0 ;;
  *) echo "unknown CONFIG=$CONFIG" >&2; exit 2 ;;
esac

if [ ! -d "$BINDIR" ]; then
  echo "missing $BINDIR; deploy first" >&2
  exit 2
fi

# Pre-flight: make sure any previous run is gone.
for p in gproxy gobs gsup gctl gplant; do
  slay -s SIGTERM "$p" >/dev/null 2>&1 || true
done
sleep 1
for p in gproxy gobs gsup gctl gplant; do
  slay -s SIGKILL "$p" >/dev/null 2>&1 || true
done
rm -f /dev/shmem/gdn_plant 2>/dev/null || true

start() {
  name="$1"; shift
  echo "[launch] starting $name: $*"
  "$@" >"$LOGDIR/$name.out" 2>"$LOGDIR/$name.err" &
  echo $! > "$LOGDIR/$name.pid"
  sleep 0.2
}

# -- plant: physics + ground truth + shm/name owner. prio 200 (set internally).
GDN_PLANT_SCENARIO="$SCENARIO" start gplant "$BINDIR/gplant"
# wait for /gdn_plant and /dev/name/local/guardian/plant
tries=0
while [ ! -e /dev/name/local/guardian/plant ] && [ $tries -lt 50 ]; do
  sleep 0.1; tries=$((tries+1))
done
if [ ! -e /dev/name/local/guardian/plant ]; then
  echo "[launch] gplant did not register guardian/plant in 5s" >&2
  tail -n 40 "$LOGDIR/gplant.err" "$LOGDIR/gplant.out" >&2
  exit 1
fi

# -- ctl: 100 Hz loop. prio 90 (set internally).
start gctl "$BINDIR/gctl"
tries=0
while [ ! -e /dev/name/local/guardian/ctrl ] && [ $tries -lt 50 ]; do
  sleep 0.1; tries=$((tries+1))
done

# -- sup: monitor + authority + perception. prio 85 (set internally).
start gsup "$BINDIR/gsup"
tries=0
while [ ! -e /dev/name/local/guardian/sup ] && [ $tries -lt 50 ]; do
  sleep 0.1; tries=$((tries+1))
done

# -- obs: UDP recorder. prio 70 — needs to be set at launch (process default is 10).
start gobs on -p 70 "$BINDIR/gobs"

# -- proxy: JSON bridge. prio 20.
if [ "$CONFIG" = "CGUID" ]; then
  start gproxy on -p 20 -u 710:760 "$BINDIR/gproxy"
else
  start gproxy on -p 20 "$BINDIR/gproxy"
fi

sleep 0.3
echo "[launch] running:"
pidin -F "%5N %-14n %4p %7P %8!b" | grep -E 'NAME|gplant|gctl|gsup|gobs|gproxy' || true
echo "[launch] $CONFIG up. Scenario=$SCENARIO. Logs in $LOGDIR."
