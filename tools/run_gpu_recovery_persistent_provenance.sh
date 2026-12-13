#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
CXXFLAGS="${CXXFLAGS:-} -Wl,--wrap=fsync" bash "$here/tools/run_storage_regressions.sh" "${1:-$here}" "$here/tests/gpu_recovery_persistent_provenance.cpp"
