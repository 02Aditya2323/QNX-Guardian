#!/usr/bin/env bash
# Boots the QNX aarch64 image in QEMU on macOS.
# Default accel: TCG (HVF asserts on this QNX image).
# Writes the QEMU pid to image/.qemu.pid so stop_qnx.sh can kill it.
# -smp 1 is mandatory per CLAUDE.md §9.6 (all R-experiments pre-register single-CPU).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
IMG="${GDN_IMAGE:-$ROOT/image}"
DISK="$IMG/disk-qemu"
KERNEL="$IMG/ifs.bin"
PIDFILE="$ROOT/image/.qemu.pid"

# QNX SDP 8.0 aarch64 images (OPT_AARCH64_VERSION=8) target QEMU "virt-4.2"
# with cortex-a57 and GICv2 memory-mapped. Homebrew QEMU 11.1.4 dropped
# virt-4.2, so we use virt-5.2 (oldest available; backward-compatible) and
# pin gic-version=2 explicitly. See $QNX_HOST/common/mkqnximage/qemu/runimage.
ACCEL="tcg,thread=multi"
CPU="cortex-a57"
MACHINE="virt-5.2,gic-version=2"
CLOCK_ARGS=()
DISK_ARGS=()
for arg in "$@";do
  case "$arg" in
    --tcg) ;;
    --icount) ACCEL="tcg,thread=single";CLOCK_ARGS=(-icount shift=auto,align=off,sleep=on -rtc clock=vm) ;;
    --hvf) ACCEL=hvf;CPU=host;DISK_ARGS=(-snapshot) ;;
    *) echo "unknown option: $arg" >&2;exit 2 ;;
  esac
done

if [[ ! -f "$DISK" || ! -f "$KERNEL" ]]; then
  echo "missing $DISK or $KERNEL" >&2
  exit 1
fi

if [[ -f "$PIDFILE" ]] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null; then
  echo "QEMU already running as pid $(cat "$PIDFILE"); stop it first." >&2
  exit 1
fi

echo "== Booting QNX (accel=$ACCEL, -smp 1, 1 GiB, ssh on 2222) =="
exec qemu-system-aarch64 \
  -accel "$ACCEL" \
  ${CLOCK_ARGS[@]+"${CLOCK_ARGS[@]}"} \
  -machine "$MACHINE" \
  -cpu "$CPU" \
  -smp 1 \
  -m 1024 \
  -drive file="$DISK",if=none,format=raw,id=drv0 \
  ${DISK_ARGS[@]+"${DISK_ARGS[@]}"} \
  -device virtio-blk-device,drive=drv0 \
  -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22,hostfwd=tcp:127.0.0.1:17000-:7000 \
  -device virtio-net-device,netdev=net0 \
  -object rng-random,filename=/dev/urandom,id=rng0 \
  -device virtio-rng-device,rng=rng0 \
  -nographic -serial mon:stdio \
  -pidfile "$PIDFILE" \
  -kernel "$KERNEL"
