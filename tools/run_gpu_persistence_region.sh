#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
TMP=$(mktemp -d);trap 'rm -rf "$TMP"' EXIT
${CXX:-g++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} -Isrc tests/gpu_persistence_region_inbox.cpp -o "$TMP/test"
"$TMP/test"
python3 - "$TMP" <<'PYOWNER'
from pathlib import Path
import sys
s=Path('src/world/chunks/Chunk_Manager.cpp').read_text();i=s.index('size_t Chunk_Manager::drain_gpu_persistence_regions(')
(Path(sys.argv[1])/'persistence_owner_extracted.inc').write_text(s[i:s.index('\n}',i)+2]+'\n')
PYOWNER
${CXX:-g++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} -Isrc -I"$TMP" tests/gpu_persistence_region_owner.cpp -o "$TMP/owner"
"$TMP/owner"
