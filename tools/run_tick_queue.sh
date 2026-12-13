#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/core/game"
# Add only an observation accessor to the old header, if absent. Both translation
# units use the same temporary header; no simulation code is changed.
header="$root/src/core/game/Tick.h"
if grep -q 'ready_storage_count()' "$header"; then cp "$header" "$tmp/core/game/Tick.h"; else
    sed '/std::size_t pending() const/a\    std::size_t ready_storage_count() const { return m_queue.size(); }' "$header" > "$tmp/core/game/Tick.h"
fi
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG ${CXXFLAGS:-} -pthread -I"$tmp" -I"$root/src" "$here/tests/tick_queue.cpp" "$root/src/core/game/Tick.cpp" -o "$tmp/test"
"$tmp/test"
