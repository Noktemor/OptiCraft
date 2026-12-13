#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
if [[ $(uname -s) != Linux ]]; then echo 'Linux required for linker fsync injection'; exit 77; fi
export CXXFLAGS="${CXXFLAGS:-} -Wl,--wrap=fsync"
"$here/tools/run_storage_regressions.sh" "${1:-$here}" "$here/tests/tick_io_isolation.cpp"
