#!/usr/bin/env bash
# Adds the QEMU virt (aarch64) board + quickstart to the SDP install.
# Run from macOS:  orb -m qnx bash ~/Desktop/QNX/scripts/setup/install_qemu_bsp.sh
set -euo pipefail
CLT="$HOME/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt"
read -r -p "myQNX email: " QUSER
read -r -s -p "myQNX password: " QPASS; echo
"$CLT" -myqnx.user "$QUSER" -myqnx.password "$QPASS" \
       -installPackage com.qnx.qnx800.quickstart.qemu,com.qnx.qnx800.target.qemuvirt
unset QPASS
echo "== Done =="
find "$HOME/qnx800" -name "startup-qemu-virt*" -o -name "startup-qemu*" 2>/dev/null | head
