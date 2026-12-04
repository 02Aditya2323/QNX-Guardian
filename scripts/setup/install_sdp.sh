#!/usr/bin/env bash
# Installs QNX Software Center + SDP 8.0 inside the OrbStack 'qnx' VM.
# Run from macOS:   orb -m qnx bash ~/Desktop/QNX/scripts/setup/install_sdp.sh
# You will: (1) read/accept the QNX EULA, (2) type your myQNX login.
set -euo pipefail

INSTALLER=/Users/aditya4/Downloads/qnx-setup-2.0.4-202501021438-linux.run
SWC="$HOME/qnx/qnxsoftwarecenter"
CLT="$SWC/qnxsoftwarecenter_clt"
SDP="$HOME/qnx800"

if [ ! -x "$CLT" ]; then
  echo "== Installing QNX Software Center (EULA shown; press q, then y to accept) =="
  sh "$INSTALLER" -- -t "$HOME/qnx" -d
fi

read -r -p "myQNX email: " QUSER
read -r -s -p "myQNX password: " QPASS; echo

echo "== Testing connection =="
"$CLT" -myqnx.user "$QUSER" -myqnx.password "$QPASS" -testConnections || true

echo "== Pulling licence keys registered on your myQNX account =="
"$CLT" -myqnx.user "$QUSER" -myqnx.password "$QPASS" -syncLicenseKeys
"$CLT" -listLicenseKeys

echo "== Installing SDP 8.0 baseline into $SDP (several GB, takes a while) =="
"$CLT" -myqnx.user "$QUSER" -myqnx.password "$QPASS" \
       -mirror -cleanInstall -destination "$SDP" -installBaseline com.qnx.qnx800
unset QPASS

grep -q qnxsdp-env.sh ~/.bashrc || echo "source $SDP/qnxsdp-env.sh" >> ~/.bashrc
source "$SDP/qnxsdp-env.sh"
echo "== Done =="; which qcc mkqnximage || echo "mkqnximage missing: tell Claude"
