#!/usr/bin/env bash
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd)"
testbin="$(mktemp /tmp/opticraft-vkstage5-XXXXXX)"
trap 'rm -f "$testbin"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -Werror -Wno-unused-function -pthread \
  -I"$repo/tools/tests/fake_vulkan" -I"$repo/src" -I"$repo/external/stb" -I"$repo/external/opensimplex" \
  "$repo/src/rendering/vulkan/streaming/GpuWorldCore.cpp" \
  "$repo/src/rendering/vulkan/streaming/VulkanChunkStreamPlan.cpp" \
  "$repo/src/rendering/vulkan/core/VulkanDeviceBuffer.cpp" \
  "$repo/src/rendering/vulkan/visibility/GpuFrustum.cpp" \
  "$repo/src/rendering/vulkan/worldgen/VulkanColumnMaterialRuntime.cpp" \
  "$repo/src/rendering/vulkan/entities/VulkanEntityPipeline.cpp" \
  "$repo/src/rendering/vulkan/entities/VulkanItemPipeline.cpp" \
  "$repo/src/rendering/vulkan/streaming/VulkanChunkStreamGpu.cpp" \
  "$repo/src/rendering/vulkan/meshing/GpuMeshTransactions.cpp" \
  "$repo/src/rendering/vulkan/meshing/VulkanChunkMeshing.cpp" \
  "$repo/src/rendering/vulkan/visibility/VulkanGpuCuller.cpp" \
  "$repo/src/rendering/vulkan/meshing/VulkanGpuMesher.cpp" \
  "$repo/src/rendering/vulkan/lighting/VulkanResidentLight.cpp" \
  "$repo/src/rendering/vulkan/meshing/VulkanMiscMesher.cpp" \
  "$repo/src/rendering/vulkan/rendering/VulkanOpaqueMaterialPipeline.cpp" \
  "$repo/src/rendering/vulkan/resources/VulkanMaterialTables.cpp" \
  "$repo/src/rendering/vulkan/resources/VulkanBlockAtlas.cpp" \
  "$repo/tools/tests/test_vulkan_stage5_mock.cpp" -o "$testbin"
"$testbin" "$repo/assets/texture/texture_atlas.png"
