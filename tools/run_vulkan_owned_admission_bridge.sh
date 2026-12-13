#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="${OPTICRAFT_TEST_BUILD:-/tmp/opticraft_owned_admission_test}"
mkdir -p "$build"
compiler="${CXX:-g++}"
read -r -a more <<< "${CXXFLAGS:--O2 -g -pthread}"
"$compiler" -std=c++20 "${more[@]}" -I"$root/src" "$root/tests/vulkan_owned_admission_bridge.cpp" -o "$build/owned_admission_bridge"
"$build/owned_admission_bridge" "$@"
python3 "$root/tests/vulkan_owned_admission_route.py" --project "$root"
