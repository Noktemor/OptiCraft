# Standalone core tests: no GLFW/OpenGL/Vulkan SDK required.
cmake_minimum_required(VERSION 3.16)
project(OptiCraftCoreTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Threads REQUIRED)
enable_testing()
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
add_library(vkcore STATIC ${ROOT}/src/rendering/vulkan/streaming/GpuWorldCore.cpp
    ${ROOT}/src/rendering/vulkan/visibility/GpuFrustum.cpp ${ROOT}/src/rendering/vulkan/streaming/VulkanChunkStreamPlan.cpp
    ${ROOT}/src/rendering/vulkan/meshing/GpuMeshTransactions.cpp)
target_include_directories(vkcore PUBLIC ${ROOT}/src ${ROOT}/external/opensimplex)
function(oc_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE vkcore Threads::Threads)
    # These tests use assert for both setup and verification. Keep them active in Release.
    if(MSVC)
        target_compile_options(${name} PRIVATE /UNDEBUG)
    else()
        target_compile_options(${name} PRIVATE -UNDEBUG)
    endif()
    add_test(NAME ${name} COMMAND ${name})
endfunction()
oc_test(world_core test_vulkan_world_core.cpp)
oc_test(chunk_stream test_vulkan_chunk_stream.cpp)
oc_test(mesh_transactions test_vulkan_mesh_transactions.cpp)
oc_test(world_policies test_vulkan_stage75_77.cpp)
oc_test(entity_batch test_vulkan_stage78_79.cpp)
oc_test(column_batch test_vulkan_stage83_85.cpp)
oc_test(material_plan test_vulkan_stage122_125.cpp)

oc_test(owned_defaults_overlay test_vulkan_stage133.cpp)

oc_test(memory_ledger test_vulkan_stage139_memory.cpp)
target_sources(memory_ledger PRIVATE ${ROOT}/src/rendering/vulkan/core/VulkanDeviceBuffer.cpp)
target_include_directories(memory_ledger PRIVATE ${CMAKE_CURRENT_LIST_DIR}/fake_vulkan)

oc_test(preview_invalidation test_vulkan_stage140_preview.cpp)

oc_test(village_window test_vulkan_stage159_village_window.cpp)

# Stage165 sparse village tile atlas: fence epochs, copy-on-write, safe reuse.
oc_test(village_tile_atlas test_vulkan_stage165_residency.cpp)

oc_test(village_tile_barriers test_vulkan_stage165_barriers.cpp)
target_include_directories(village_tile_barriers PRIVATE ${CMAKE_CURRENT_LIST_DIR}/fake_vulkan)

# Stage166: fence-backed producer coordination without any Vulkan SDK.
oc_test(village_tile_submissions test_vulkan_stage166_submissions.cpp)

# Stage166 actual Vulkan command recorder verified with a fake driver.
oc_test(village_tile_recorder test_vulkan_stage166_recorder.cpp)
target_sources(village_tile_recorder PRIVATE ${ROOT}/src/rendering/vulkan/worldgen/villages/VulkanVillageTileRuntime.cpp ${ROOT}/src/rendering/vulkan/core/VulkanDeviceBuffer.cpp)
target_include_directories(village_tile_recorder PRIVATE ${CMAKE_CURRENT_LIST_DIR}/fake_vulkan)

# Stage167: immutable reader snapshots and exact GPU reader fence lifetime.
oc_test(village_tile_reader test_vulkan_stage167_reader.cpp)

# Stage168: native Site/Layout Vulkan descriptor ABI and exact reader lease.
oc_test(village_sampler_recorder test_vulkan_stage168_sampler.cpp)
target_sources(village_sampler_recorder PRIVATE ${ROOT}/src/rendering/vulkan/worldgen/villages/VulkanVillageSamplerRuntime.cpp)
target_include_directories(village_sampler_recorder PRIVATE ${CMAKE_CURRENT_LIST_DIR}/fake_vulkan)
