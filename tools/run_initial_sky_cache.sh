#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
bash "$root/tools/run_storage_regressions.sh" "$root" "$root/tests/initial_sky_cache.cpp"
