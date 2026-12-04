#!/usr/bin/env bash
# ssh wrapper: logs into the QEMU-hosted QNX guest as root via the hostfwd port.
# The guest's root authorized_keys was baked with our ed25519 pubkey at image build.
set -euo pipefail
exec ssh -p 2222 \
  -o StrictHostKeyChecking=accept-new \
  -o UserKnownHostsFile="$HOME/.ssh/known_hosts_qnx" \
  -o LogLevel=ERROR \
  -i "$HOME/.ssh/id_ed25519" \
  root@localhost "$@"
