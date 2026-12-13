#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
if [[ $(uname -s) == Linux ]]; then
  export CXXFLAGS="${CXXFLAGS:-} -DOPTICRAFT_TEST_WRAP_FSYNC -Wl,--wrap=fsync"
fi
"$here/tools/run_storage_regressions.sh" "${1:-$here}" "$here/tests/region_spatial_index.cpp"
