#!/usr/bin/env bash
# Installs the QNX virtio driver packages missing from the base SDP 8.0 install.
# Needed because mkqnximage's aarch64 template references devb-virtio, but the
# base SDP ships only devb-ahci/nvme/ram for aarch64le. These packages supply
# devb-virtio (block), devc-virtio (console) and startup-virtio for QEMU virt.
# Run: orb -m qnx bash ~/Desktop/QNX/scripts/setup/install_virtio_drivers.sh
set -euo pipefail
CLT="$HOME/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt"
read -r -p "myQNX email: " QUSER
read -r -s -p "myQNX password: " QPASS; echo
"$CLT" -myqnx.user "$QUSER" -myqnx.password "$QPASS" \
       -installPackage \
       com.qnx.qnx800.target.driver.virtio,\
com.qnx.qnx800.target.driver.virtio.devb,\
com.qnx.qnx800.target.driver.virtio.devc,\
com.qnx.qnx800.target.driver.virtio.startup
unset QPASS
echo "== Done. Checking for devb-virtio =="
ls -la "$HOME/qnx800/target/qnx/aarch64le/sbin/devb-virtio" 2>/dev/null \
  && echo "OK: devb-virtio installed for aarch64le" \
  || echo "WARNING: devb-virtio still missing"
