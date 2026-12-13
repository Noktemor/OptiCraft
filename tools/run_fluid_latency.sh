#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
"$here/tools/run_fluid_queue.sh" "${1:-$here}" "$here/tests/fluid_latency.cpp"
