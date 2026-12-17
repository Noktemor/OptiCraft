#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
SOURCE=${1:-$PWD}
TMP=$(mktemp -d /tmp/oc_prom_request.XXXXXX);trap 'rm -rf "$TMP"' EXIT
FLAGS=()
if grep -q "enum class Apply_Result" "$SOURCE/src/world/chunks/Gpu_Promotion_Commit_Inbox.h";then FLAGS+=(-DOC_PROM_ACCEPTED);fi
if grep -q 'drain_gpu_promotion_requests' "$SOURCE/src/world/chunks/Chunk_Manager.cpp";then FLAGS+=(-DOC_PROM_REQUEST_NEW);fi
python3 - "$SOURCE" "$TMP" <<'PY'
import sys
from pathlib import Path
root=Path(sys.argv[1]);tmp=Path(sys.argv[2]);p='src/world/chunks/Chunk_Manager.cpp';q='src/rendering/vulkan/streaming/OwnedChunkPromotion.h'
def body(path,signature):
 s=(root/path).read_text();i=s.find(signature);return s[i:s.index('\n}',i)+2] if i>=0 else ''
(tmp/'promotion_request_extracted.inc').write_text('\n'.join([body(p,'uint64_t Chunk_Manager::reserve_gpu_chunk_promotion('),body(p,'bool Chunk_Manager::cancel_gpu_chunk_promotion('),body(p,'size_t Chunk_Manager::drain_gpu_chunk_promotion_cancels('),body(p,'size_t Chunk_Manager::drain_gpu_promotion_requests('),body(p,'void Chunk_Manager::cancel_all_gpu_promotions('),body(q,'inline std::optional<VulkanChunkStreamGpu::PromotionToken> beginOwnedChunkPromotion('),body(q,'inline bool cancelOwnedChunkPromotion(')])+'\n')
s=(root/'src/rendering/vulkan/streaming/OwnedChunkPromotionScheduler.h').read_text();(tmp/'promotion_scheduler_extracted.inc').write_text('\n'.join(l for l in s.splitlines() if not l.startswith('#include "'))+'\n')
PY
${CXX:-g++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} "${FLAGS[@]}" -I"$TMP" -I"$SOURCE/src" tests/gpu_promotion_request.cpp -o "$TMP/test"
"$TMP/test"
