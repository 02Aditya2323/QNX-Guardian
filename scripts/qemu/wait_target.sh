#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
for attempt in {1..30};do
 if bash "$ROOT/scripts/qemu/ssh_target.sh" 'echo ready' >/dev/null 2>&1;then echo 'QNX SSH ready';exit 0;fi
 sleep 1
done
echo 'QNX SSH did not become ready; inspect the boot log.' >&2
exit 1
