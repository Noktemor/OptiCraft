#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d);trap 'rm -rf "$build"' EXIT
"${CXX:-g++}" -std=c++20 -pthread -O2 ${CPPFLAGS:-} ${CXXFLAGS:-} -Isrc tests/simulation_dispatch_owner.cpp src/core/game/Tick.cpp -o "$build/test"
"$build/test"
