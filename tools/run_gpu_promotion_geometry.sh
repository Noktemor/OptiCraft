#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
SOURCE=${1:-$PWD}; TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
FLAGS=(); if grep -q beginPromotionReplacement "$SOURCE/src/rendering/vulkan/streaming/VulkanChunkStreamPlan.h"; then FLAGS+=(-DOC_GEOMETRY_HANDOFF); fi
S="$SOURCE/src/rendering/vulkan"
${CXX:-g++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} "${FLAGS[@]}" -I"$SOURCE/src" -I"${OC_GLM_INCLUDE:-/usr/include}" tests/gpu_promotion_geometry.cpp "$S/streaming/VulkanChunkStreamPlan.cpp" "$S/streaming/GpuWorldCore.cpp" "$S/meshing/GpuMeshTransactions.cpp" -o "$TMP/test"
"$TMP/test"
