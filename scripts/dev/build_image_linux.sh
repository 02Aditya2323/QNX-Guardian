#!/usr/bin/env bash
# Invoked inside the EXISTING OrbStack qnx machine. No installations/downloads.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
MODE="${1:-secure}"
source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null
cd "$HOME/qnx-image"
case "$MODE" in
 secure|KR2|KR3)
  POLICY="$ROOT/target/policy/p0.pol"
  if [[ "$MODE" != secure ]];then
   POLICY="$ROOT/build/policy-$MODE.pol"
   cat "$ROOT/target/policy/p0.pol" > "$POLICY"
   if [[ "$MODE" == KR2 ]];then echo 'allow ai_t ctrl_t:channel connect;' >> "$POLICY";fi
   if [[ "$MODE" == KR3 ]];then echo 'allow ai_t self:ability { nonroot priority:1-253 };' >> "$POLICY";fi
  fi
  SECPOL=secure;MARKER=secure ;;
 nopolicy) POLICY=none;SECPOL=no;MARKER=nopolicy ;;
 *) echo 'mode must be secure, nopolicy, KR2 or KR3' >&2;exit 2 ;;
esac
# The marker is immutable in the boot image; launcher refuses mislabelled runs.
cat > local/snippets/ifs_files.custom <<EOF
[perms=0444] guardian-image = {
$MARKER
}
EOF
mkqnximage --clean --noprompt --type=qemu --arch=aarch64le --cpu=1 --secpol="$SECPOL" --policy="$POLICY" > "$ROOT/build/image-$MODE.log" 2>&1
mkdir -p "$ROOT/image/$MODE"
cp output/ifs.bin output/disk-qemu "$ROOT/image/$MODE/"
cp output/build/ifs.build output/build/startup.sh "$ROOT/image/$MODE/"
if [[ "$POLICY" != none ]];then cp "$POLICY" "$ROOT/image/$MODE/policy.pol";cp output/build/secpol.bin "$ROOT/image/$MODE/policy.bin";fi
printf '%s\n' "$MODE" > "$ROOT/image/$MODE/mode"
echo "built $MODE image (existing SDK; no downloads)"
