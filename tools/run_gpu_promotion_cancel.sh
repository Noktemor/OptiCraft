#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$(pwd); SOURCE=${1:-$ROOT}
TMP=$(mktemp -d /tmp/oc_prom_cancel.XXXXXX);trap 'rm -rf "$TMP"' EXIT
FLAGS=()
if grep -q 'drain_gpu_chunk_promotion_cancels' "$SOURCE/src/world/chunks/Chunk_Manager.cpp";then FLAGS+=(-DOC_PROM_CANCEL_NEW);fi
if grep -q 'drain_gpu_promotion_requests' "$SOURCE/src/world/chunks/Chunk_Manager.cpp";then FLAGS+=(-DOC_PROM_REQUEST_NEW);fi
python3 - "$SOURCE" "$TMP" <<'PY'
import sys
from pathlib import Path
root=Path(sys.argv[1]);out=Path(sys.argv[2])/'promotion_cancel_extracted.inc'
def body(path,signature):
 s=(root/path).read_text();i=s.find(signature)
 return s[i:s.index('\n}',i)+2] if i>=0 else ''
p='src/world/chunks/Chunk_Manager.cpp';q='src/rendering/vulkan/streaming/OwnedChunkPromotion.h'
out.write_text('\n'.join([body(p,'uint64_t Chunk_Manager::reserve_gpu_chunk_promotion('),body(p,'bool Chunk_Manager::cancel_gpu_chunk_promotion('),body(p,'size_t Chunk_Manager::drain_gpu_chunk_promotion_cancels('),body(p,'void Chunk_Manager::cancel_all_gpu_promotions('),body(p,'size_t Chunk_Manager::drain_gpu_promotion_requests('),body(q,'inline std::optional<VulkanChunkStreamGpu::PromotionToken> beginOwnedChunkPromotion('),body(q,'inline bool cancelOwnedChunkPromotion(')])+'\n')
PY
${CXX:-g++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} "${FLAGS[@]}" -I"$TMP" -I"$SOURCE/src" tests/gpu_promotion_cancel.cpp -o "$TMP/test"
"$TMP/test"
