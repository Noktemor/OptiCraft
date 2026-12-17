#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
export CXXFLAGS="${CXXFLAGS:-} -DOPTICRAFT_TEST_LOCAL_LIGHT_REGISTRY"
bash "$root/tools/run_storage_regressions.sh" "$root" "$root/tests/local_block_light_storage.cpp"
