#!/usr/bin/env bash
# Linux real Region_File test; before uses separate single-chunk writes.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
flags='-Wl,--wrap=fsync'
if [[ ${2:-} == before ]]; then flags+=' -DOC_BEFORE'; fi
CXXFLAGS="${CXXFLAGS:-} $flags" bash "$here/tools/run_storage_regressions.sh" "${1:-$here}" "$here/tests/gpu_recovery_batch.cpp"
