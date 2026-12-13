#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$(pwd); SOURCE=${1:-$ROOT}
TMP=$(mktemp -d /tmp/oc_gpu_retire.XXXXXX);trap 'rm -rf "$TMP"' EXIT
FLAGS=()
if grep -q 'drain_retired_gpu_chunk_releases' "$SOURCE/src/world/chunks/Chunk_Manager.cpp";then FLAGS+=(-DOC_RETIRE_NEW);fi
python3 - "$SOURCE" "$TMP" <<'PY'
import sys
from pathlib import Path
root=Path(sys.argv[1]);out=Path(sys.argv[2])/'retirement_extracted.inc'
def body(path,signature):
 s=(root/path).read_text();i=s.find(signature)
 return s[i:s.index('\n}',i)+2] if i>=0 else ''
p='src/rendering/vulkan/streaming/OwnedChunkPromotion.h'
out.write_text('\n'.join([body(p,'inline bool claimedChunkCurrent('),body(p,'inline bool releaseRetiredGpuChunk('),body('src/world/chunks/Chunk_Manager.cpp','size_t Chunk_Manager::drain_retired_gpu_chunk_releases(')])+'\n')
PY
${CXX:-g++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} "${FLAGS[@]}" -I"$TMP" -I"$SOURCE/src" tests/gpu_claim_retirement.cpp -o "$TMP/test"
"$TMP/test"
