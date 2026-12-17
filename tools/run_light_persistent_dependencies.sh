#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
export CXXFLAGS="${CXXFLAGS:-} -DOPTICRAFT_TEST_LOCAL_LIGHT_REGISTRY"
if [[ $(uname -s) == Linux ]]; then
  export CXXFLAGS="$CXXFLAGS -DOPTICRAFT_TEST_WRAP_FSYNC -Wl,--wrap=fsync"
fi
bash "$root/tools/run_storage_regressions.sh" "$root" "$root/tests/light_persistent_dependencies.cpp"
