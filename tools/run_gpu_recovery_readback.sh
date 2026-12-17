#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source_dir=${1:-.}
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
python3 - "$source_dir" "$tmp" <<'PY'
from pathlib import Path
import sys
s=(Path(sys.argv[1])/'src/rendering/vulkan/streaming/OwnedChunkPersistence.h').read_text()
a=s.index('        const size_t count=std::min(size_t(64),candidates.size());')
b=s.index('\n    }',a)
(Path(sys.argv[2])/'readback_admission.inc').write_text(s[a:b]+'\n')
PY
${CXX:-g++} -std=c++20 -O2 ${CXXFLAGS:-} -I"$tmp" tests/gpu_recovery_readback.cpp -o "$tmp/test"
"$tmp/test"
