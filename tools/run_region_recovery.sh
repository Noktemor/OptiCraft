#!/usr/bin/env bash
# Real storage implementation on the limited test bench. Linux: linker-only
# fsync fault injection, no test hooks in production. Optional source root.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
if [[ $(uname -s) == Linux ]]; then
    export CXXFLAGS="${CXXFLAGS:-} -DOPTICRAFT_TEST_WRAP_FSYNC -Wl,--wrap=fsync"
fi
"$here/tools/run_storage_regressions.sh" "${1:-$here}" "$here/tests/region_recovery.cpp"
