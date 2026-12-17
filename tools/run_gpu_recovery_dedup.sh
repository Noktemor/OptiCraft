#!/usr/bin/env bash
# Linux fsync-count / fault injection against actual region storage, no GPU.
# Usage: ./tools/run_gpu_recovery_dedup.sh [source-root] [before]
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
if [[ $(uname -s) != Linux ]]; then echo 'Linux fsync wrapper required' >&2; exit 2; fi
flags='-Wl,--wrap=fsync'
if [[ ${2:-} == before ]]; then flags+=' -DOC_BEFORE'; fi
CXXFLAGS="${CXXFLAGS:-} $flags" bash "$here/tools/run_storage_regressions.sh" "${1:-$here}" "$here/tests/gpu_recovery_dedup.cpp"
