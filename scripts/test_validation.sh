#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build-host
clang -O2 -g -std=c11 -D_DEFAULT_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Itarget/common tests/host/test_validation.c \
    target/common/{libgdn_geom,libgdn_dyn,libgdn_ctl,gdn_rollout}.c -o build-host/test_validation
exec build-host/test_validation
