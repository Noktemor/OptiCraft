#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
"$root/tools/run_storage_regressions.sh" "${1:-$root}" "$root/tests/checkpoint_background_admission.cpp"
