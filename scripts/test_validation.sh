#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build-host
compiler="${CC:-clang}"
if [[ -z "${CC:-}" && -x /opt/homebrew/opt/llvm/bin/clang ]]; then
    compiler=/opt/homebrew/opt/llvm/bin/clang
fi
"$compiler" -O2 -g -std=c11 -D_DEFAULT_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Itarget/common tests/host/test_validation.c \
    target/common/{libgdn_geom,libgdn_dyn,libgdn_ctl,gdn_rollout}.c -o build-host/test_validation
exec build-host/test_validation
