#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$(pwd)
SOURCE=${1:-$ROOT}
TMP=$(mktemp -d /tmp/oc_owned_column_pub.XXXXXX)
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/rendering/vulkan/streaming" "$TMP/rendering/vulkan/worldgen" "$TMP/rendering/vulkan/rendering" "$TMP/world/generation"
for path in rendering/vulkan/streaming/OwnedChunkPromotion.h rendering/vulkan/worldgen/VulkanMaterialWorldgen.h rendering/vulkan/rendering/SurfaceLod.h world/generation/Gpu_Owned_Column_Batch.h;do
 printf '#include "common.h"\n' > "$TMP/$path"
done
FLAGS=()
if grep -q start_restored "$SOURCE/src/rendering/vulkan/streaming/OwnedColumnProducer.h";then FLAGS+=(-DOC_RESTORE_NEW);fi
if grep -q recoverySnapshotDurable "$SOURCE/src/rendering/vulkan/streaming/OwnedChunkPromotion.h";then FLAGS+=(-DOC_READBACK_NEW);fi
if grep -q OwnedRecoveryBatch "$SOURCE/src/rendering/vulkan/streaming/OwnedColumnProducer.h";then FLAGS+=(-DOC_BATCH_NEW);fi
if grep -q 'OwnedRecoveryJob' "$SOURCE/src/rendering/vulkan/streaming/OwnedColumnProducer.h";then
 FLAGS+=(-DOC_RECOVERY_NEW)
 printf '#include "common.h"\n' > "$TMP/rendering/vulkan/streaming/OwnedRecoveryJob.h"
fi
if grep -q 'request_gpu_claim_publication' "$SOURCE/src/rendering/vulkan/streaming/OwnedColumnProducer.h";then
 FLAGS+=(-DOC_PUBLICATION_NEW)
 python3 - "$SOURCE" "$TMP" <<'PY'
import sys
from pathlib import Path
s=(Path(sys.argv[1])/'src/world/chunks/Chunk_Manager.cpp').read_text();i=s.index('size_t Chunk_Manager::drain_gpu_claim_publications(');e=s.index('\n}',i)+2
(Path(sys.argv[2])/'owner_drain.inc').write_text(s[i:e]+'\n')
PY
fi
${CXX:-g++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} "${FLAGS[@]}" -I"$TMP" -I"$ROOT/tests/stubs/owned_column_publication" -I"$SOURCE/src" -I"$ROOT/src" tests/owned_column_publication.cpp -o "$TMP/test"
"$TMP/test"
