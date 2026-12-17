#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
"$here/tools/run_storage_regressions.sh" "${1:-$here}" "$here/tests/dimension_storage.cpp"
