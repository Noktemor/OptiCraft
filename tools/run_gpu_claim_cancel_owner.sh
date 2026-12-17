#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="${OPTICRAFT_TEST_BUILD:-/tmp/opticraft_gpu_claim_cancel_owner}"
mkdir -p "$build"
compiler="${CXX:-g++}"
read -r -a extra <<< "${CXXFLAGS:--O2 -g -pthread}"
"$compiler" -std=c++20 "${extra[@]}" -pthread -I"$root/src" \
    "$root/tests/gpu_claim_cancel_owner.cpp" -o "$build/gpu_claim_cancel_owner"
"$build/gpu_claim_cancel_owner"
python3 "$root/tests/gpu_claim_cancel_route.py" --project "$root"
