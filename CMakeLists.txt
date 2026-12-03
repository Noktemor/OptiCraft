cmake_minimum_required(VERSION 3.16)
project(OptiCraft VERSION 0.13.2)

option(OPTICRAFT_WORLDGEN_PARITY_AUDIT "Compare every GPU-generated chunk with CPU and count mismatches" OFF)
# Release never contains the CPU oracle, even if a stale cache enables the option.
add_compile_definitions($<$<AND:$<BOOL:${OPTICRAFT_WORLDGEN_PARITY_AUDIT}>,$<NOT:$<CONFIG:Release>>>:OPTICRAFT_WORLDGEN_PARITY_AUDIT=1>)

# =============== Настройки ===============
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Без этого блока `cmake ..` без явного -DCMAKE_BUILD_TYPE собирает с -O0, то есть
# вообще без оптимизаций. Для генератора мира, который состоит из вызовов шума,
# это само по себе замедление в несколько раз.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Тип сборки" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
            Debug Release RelWithDebInfo MinSizeRel)
    message(STATUS "CMAKE_BUILD_TYPE не задан — используется Release")
endif()

# Нативные инструкции ускоряют шум/битовые очереди. Для локальной игры включены,
# так как сборка запускается на той же машине. Для переносимого релиза отключить:
# -DOPTICRAFT_NATIVE_ARCH=OFF.
option(OPTICRAFT_NATIVE_ARCH "Оптимизировать под процессор сборочной машины" ON)

# Межмодульная оптимизация (LTO) в Release включена по умолчанию: это позволяет
# оптимизатору видеть мелкие функции шума/сеток между .cpp-файлами. При необходимости
# её можно отключить через -DOPTICRAFT_LTO=OFF; время линковки может увеличиться.
option(OPTICRAFT_LTO "Включить LTO в Release" ON)

# Удобно для IDE (VS Code, CLion и т.д.)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# =============== Пути ===============
set(SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)

# =============== Все исходные файлы ===============
set(SOURCES
        main.cpp

        # commands
        ${SRC_DIR}/commands/Command_System.cpp

        # core
        ${SRC_DIR}/core/app/Application.cpp
        ${SRC_DIR}/core/game/Game.cpp
        ${SRC_DIR}/audio/WorldAudio.cpp
        ${SRC_DIR}/core/game/Day_Night_Cycle.cpp
        ${SRC_DIR}/core/game/Weather_Cycle.cpp
        ${SRC_DIR}/core/game/Tick.cpp
        ${SRC_DIR}/mobs/Boss.cpp
        ${SRC_DIR}/mobs/Knight_Ai.cpp
        ${SRC_DIR}/mobs/Mobs_Update.cpp
        ${SRC_DIR}/mobs/navigation/Navigation_System.cpp

        # entities
        ${SRC_DIR}/entities/player/Camera.cpp
        ${SRC_DIR}/entities/player/Player.cpp
        ${SRC_DIR}/entities/player/Player_Model.cpp
        ${SRC_DIR}/entities/player/Inventory.cpp
        ${SRC_DIR}/mobs/village/Village_System.cpp
        ${SRC_DIR}/entities/items/Dropped_Item.cpp

        # input
        ${SRC_DIR}/input/Input_Manager.cpp

        # rendering
        ${SRC_DIR}/rendering/capture/Isometric_Capture.cpp
        ${SRC_DIR}/rendering/Renderer.cpp
        ${SRC_DIR}/rendering/vulkan/streaming/VulkanGameChunkFeed.cpp
        ${SRC_DIR}/rendering/Shader.cpp
        ${SRC_DIR}/rendering/atlas/Texture_Atlas.cpp
        ${SRC_DIR}/rendering/atlas/Atlas_Registry.cpp

        # utils
        ${SRC_DIR}/utils/logging/Logger.cpp
        ${SRC_DIR}/utils/text/Json.cpp
        ${SRC_DIR}/utils/binary/Binary_Json.cpp
        ${SRC_DIR}/utils/text/Localization.cpp

        # world
        ${SRC_DIR}/world/blocks/Block.cpp
        ${SRC_DIR}/world/blocks/Block_Entity.cpp
        ${SRC_DIR}/world/blocks/Block_Entity_Store.cpp
        ${SRC_DIR}/world/crafting/Recipe.cpp
        ${SRC_DIR}/world/crafting/Crop_Manager.cpp
        ${SRC_DIR}/world/crafting/Sapling_Manager.cpp
        ${SRC_DIR}/world/logic/Logic_Manager.cpp
        ${SRC_DIR}/world/crafting/Smelting.cpp
        ${SRC_DIR}/world/storage/Region_File.cpp
        ${SRC_DIR}/world/storage/Chunk_IO.cpp
        ${SRC_DIR}/world/generation/Biome.cpp
        ${SRC_DIR}/world/generation/Cave_Network.cpp
        ${SRC_DIR}/world/generation/River_Network.cpp
        ${SRC_DIR}/world/generation/Structure_Placement.cpp
        ${SRC_DIR}/world/generation/Structure_Pack.cpp
        ${SRC_DIR}/world/generation/Village_Layout.cpp
        ${SRC_DIR}/world/blocks/Block_Interaction.cpp
        ${SRC_DIR}/world/chunks/Chunk.cpp
        ${SRC_DIR}/world/chunks/Chunk_Manager.cpp
        ${SRC_DIR}/world/generation/Generation_Type.cpp
        ${SRC_DIR}/world/generation/Structures.cpp
        ${SRC_DIR}/world/generation/Tree_Generator.cpp
        ${SRC_DIR}/world/generation/Tree_Pack.cpp
        ${SRC_DIR}/world/generation/World_Generator.cpp
        ${SRC_DIR}/world/generation/Gpu_Worldgen.cpp
        ${SRC_DIR}/world/storage/World_File.cpp
        ${SRC_DIR}/world/fluids/Fluid_Simulator.cpp
        ${SRC_DIR}/world/dimensions/Dimension.cpp
        ${SRC_DIR}/world/structures/Dungeon_Layout.cpp
        ${SRC_DIR}/world/structures/Mine_Layout.cpp
        ${SRC_DIR}/world/structures/Temple_Layout.cpp
        ${SRC_DIR}/world/structures/Ocean_Layout.cpp
        ${SRC_DIR}/world/structures/Fortress_Layout.cpp

        # physics
        ${SRC_DIR}/physics/Raycast.cpp
        ${SRC_DIR}/physics/Liquid_Physics.cpp

        # hud
        ${SRC_DIR}/hud/Hud.cpp
        ${SRC_DIR}/hud/Minimap.cpp
        ${SRC_DIR}/hud/Hud_Screens.cpp
        ${SRC_DIR}/hud/layouts/Panel_Layouts.cpp

        # mobs
        ${SRC_DIR}/mobs/Mob_Model.cpp
        ${SRC_DIR}/mobs/Mob.cpp
        ${SRC_DIR}/mobs/Mob_Equipment.h
        ${SRC_DIR}/mobs/Mob_Hit_Zone.h

        # entities/AI
        ${SRC_DIR}/entities/animals/ai/Pig_AI.cpp
        ${SRC_DIR}/entities/animals/Pig.cpp
        ${SRC_DIR}/entities/animals/Passive_Animal.cpp
        ${SRC_DIR}/entities/hostile/Hostile_Mob.cpp
        ${SRC_DIR}/entities/animals/ai/Horse_AI.cpp
        ${SRC_DIR}/entities/animals/Horse.cpp
        src/world/blocks/Block_Shapes.cpp
        src/entities/effects/Status_Effects.cpp
)

set(PLATFORM_SOURCES
        ${SRC_DIR}/core/app/Window.cpp
        ${SRC_DIR}/world/blocks/Block_Types.cpp
        ${SRC_DIR}/rendering/atlas/Texture.cpp
)

set(THIRD_PARTY_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/external/glad/src/gl.c
        # шум для генерации мира (OpenSimplex2S, C)
        ${CMAKE_CURRENT_SOURCE_DIR}/external/opensimplex/OpenSimplex2S.c
)

# =============== Инструмент json -> OCJB (tools/json2bin) ===============
# Переводит ассеты (blocks.json, рецепты, атласы, ...) в бинарный формат *.ocb и читает их обратно.
add_executable(json2bin
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/json2bin/json2bin.cpp
        ${SRC_DIR}/utils/binary/Binary_Json.cpp
        ${SRC_DIR}/utils/text/Json.cpp
        ${SRC_DIR}/utils/logging/Logger.cpp
)
target_include_directories(json2bin PRIVATE ${SRC_DIR})

# =============== Офлайновый сборщик assets/trees/trees.tree ===============
# Не входит в обычную сборку/игровой исполняемый файл. Запускается вручную при
# изменении исходных вариантов деревьев; не участвует в генерации чанков.
add_executable(treepack EXCLUDE_FROM_ALL
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/treepack/treepack.cpp
        ${SRC_DIR}/world/generation/Tree_Generator.cpp
        ${SRC_DIR}/world/generation/Tree_Pack.cpp)
target_include_directories(treepack PRIVATE ${SRC_DIR})

# =============== Создаём исполняемый файл ===============
add_executable(${PROJECT_NAME}
        ${SOURCES}
        ${PLATFORM_SOURCES}
        ${THIRD_PARTY_SOURCES}
)

# Добавляем заголовочные файлы (чтобы они отображались в IDE)
target_sources(${PROJECT_NAME} PRIVATE
        ${SRC_DIR}/commands/Command_System.h
        ${SRC_DIR}/core/app/Application.h
        ${SRC_DIR}/core/game/Game.h
        ${SRC_DIR}/core/game/Tick.h
        ${SRC_DIR}/core/app/Window.h

        ${SRC_DIR}/entities/player/Camera.h
        ${SRC_DIR}/entities/player/Player.h
        ${SRC_DIR}/entities/items/Dropped_Item.h

        ${SRC_DIR}/input/Input_Call_Backs.h
        ${SRC_DIR}/input/Input_Manager.h

        ${SRC_DIR}/rendering/Frustum.h
        ${SRC_DIR}/rendering/capture/Isometric_Capture.h
        ${SRC_DIR}/rendering/Renderer.h
        ${SRC_DIR}/rendering/Shader.h
        ${SRC_DIR}/utils/concurrency/Render_Worker_Pool.h
        ${SRC_DIR}/rendering/atlas/Texture_Atlas.h
        ${SRC_DIR}/rendering/atlas/Atlas_Registry.h

        ${SRC_DIR}/utils/configs/Config_Camera.h
        ${SRC_DIR}/utils/configs/Config_Capture.h
        ${SRC_DIR}/utils/configs/Config_Effects.h
        ${SRC_DIR}/utils/configs/Config_Farming.h
        ${SRC_DIR}/utils/configs/Config_Items.h
        ${SRC_DIR}/utils/configs/Config_Mobs.h
        ${SRC_DIR}/utils/configs/Config_Physics.h
        ${SRC_DIR}/utils/configs/Config_Player.h
        ${SRC_DIR}/utils/configs/Config_Render.h
        ${SRC_DIR}/utils/configs/Config_Window.h
        ${SRC_DIR}/utils/configs/Config_World.h
        ${SRC_DIR}/math/Hash_Utils.h
        ${SRC_DIR}/utils/logging/Logger.h
        ${SRC_DIR}/math/Math_Helpers.h
        ${SRC_DIR}/math/PerlinNoise.h
        ${SRC_DIR}/rendering/atlas/Texture.h
        ${SRC_DIR}/utils/text/Json.h
        ${SRC_DIR}/utils/text/Localization.h

        ${SRC_DIR}/world/blocks/Block.h
        ${SRC_DIR}/world/blocks/Block_Entity.h
        ${SRC_DIR}/world/blocks/Block_Entity_Store.h
        ${SRC_DIR}/world/crafting/Recipe.h
        ${SRC_DIR}/world/crafting/Smelting.h
        ${SRC_DIR}/world/blocks/Container_Session.h
        ${SRC_DIR}/world/blocks/Block_Types.h
        ${SRC_DIR}/world/generation/Biome.h
        ${SRC_DIR}/world/generation/Cave_Network.h
        ${SRC_DIR}/world/generation/River_Network.h
        ${SRC_DIR}/world/generation/Structure_Placement.h
        ${SRC_DIR}/world/generation/Structure_Pack.h
        ${SRC_DIR}/world/generation/Village_Layout.h
        ${SRC_DIR}/world/generation/Gpu_Village_Layout.h
        ${SRC_DIR}/world/generation/Gpu_Village_Sites.h
        ${SRC_DIR}/world/generation/Gpu_Village_Compact.h
        ${SRC_DIR}/world/generation/Structure_Adapters.h
        ${SRC_DIR}/world/blocks/Block_Interaction.h
        ${SRC_DIR}/world/chunks/Chunk.h
        ${SRC_DIR}/world/chunks/Chunk_Manager.h
        ${SRC_DIR}/world/generation/Generation_Type.h
        ${SRC_DIR}/world/generation/Structures.h
        ${SRC_DIR}/world/generation/Tree_Generator.h
        ${SRC_DIR}/world/generation/Tree_Pack.h
        ${SRC_DIR}/world/generation/World_Generator.h
        ${SRC_DIR}/world/storage/World_File.h
        ${SRC_DIR}/world/storage/Region_File.h
        ${SRC_DIR}/world/storage/Chunk_IO.h

        ${SRC_DIR}/physics/Raycast.h

        ${SRC_DIR}/hud/Hud.h
        ${SRC_DIR}/hud/layouts/Panel_Layouts.h

        ${SRC_DIR}/mobs/Mob_Model.h
        ${SRC_DIR}/mobs/Mob.h
        ${SRC_DIR}/mobs/village/Village_Rules.h
        ${SRC_DIR}/mobs/village/Village_System.h
        ${SRC_DIR}/mobs/Knight_Ai.h
        ${SRC_DIR}/mobs/Mobs_Update.h

        ${SRC_DIR}/entities/animals/ai/Pig_AI.h
        ${SRC_DIR}/entities/animals/Pig.h
        ${SRC_DIR}/entities/animals/ai/Horse_AI.h
        ${SRC_DIR}/entities/animals/Horse.h
        ${SRC_DIR}/entities/animals/Passive_Animal.h
        ${SRC_DIR}/entities/hostile/Hostile_Mob.h
)

# =============== Профайлер Tracy (клиент) ===============
# Исходники Tracy лежат в external/tracy и НЕ хранятся в git (см. .gitignore).
# Без этой папки проект собирается как обычно, макросы OC_ZONE/OC_FRAME_MARK становятся пустыми.
# Отключить вручную: -DOPTICRAFT_TRACY=OFF.
option(OPTICRAFT_TRACY "Собрать клиент Tracy (нужна папка external/tracy)" ON)
set(OPTICRAFT_TRACY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/tracy" CACHE PATH
        "Каталог исходников Tracy; можно указать установленную локальную копию")
if(OPTICRAFT_TRACY AND EXISTS ${OPTICRAFT_TRACY_DIR}/public/TracyClient.cpp)
    target_sources(${PROJECT_NAME} PRIVATE ${OPTICRAFT_TRACY_DIR}/public/TracyClient.cpp)
    target_include_directories(${PROJECT_NAME} PRIVATE ${OPTICRAFT_TRACY_DIR}/public)
    target_compile_definitions(${PROJECT_NAME} PRIVATE TRACY_ENABLE)
    message(STATUS "Tracy: клиент включён (${OPTICRAFT_TRACY_DIR})")
elseif(OPTICRAFT_TRACY)
    message(WARNING "Tracy: external/tracy не найден — сборка без профайлера")
endif()

# =============== Профайлер Tracy (GUI, цель tracy-profiler) ===============
# Отдельная цель, которая НЕ входит в обычную сборку (EXCLUDE_FROM_ALL): собирается,
# только когда её запускают (CLion: run-конфигурация tracy-profiler или cmake --build . --target tracy-profiler).
# Linux: X11-бэкенд (LEGACY), без диалога выбора файлов — меньше системных зависимостей.
# Нужны пакеты: libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl-dev libzstd-dev libcapstone-dev (Debian/Ubuntu).
# Выключить при необходимости: -DOPTICRAFT_TRACY_PROFILER=OFF.
option(OPTICRAFT_TRACY_PROFILER "Добавить цель tracy-profiler (GUI), собирается по запросу" OFF)
if(OPTICRAFT_TRACY_PROFILER AND EXISTS ${OPTICRAFT_TRACY_DIR}/profiler/CMakeLists.txt)
    if(UNIX AND NOT APPLE)
        # Системные зависимости профайлера на Linux: glfw3 (pkg-config) и X11.
        # Если их нет — не валим конфигурацию всего проекта, а только предупреждаем.
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(OC_TRACY_GLFW QUIET glfw3)
        endif()
        find_package(X11 QUIET)
        if(OC_TRACY_GLFW_FOUND AND X11_FOUND)
            set(LEGACY ON)
            set(NO_FILESELECTOR ON)
            add_subdirectory(${OPTICRAFT_TRACY_DIR}/profiler ${CMAKE_BINARY_DIR}/tracy-profiler EXCLUDE_FROM_ALL)
        else()
            message(WARNING "tracy-profiler пропущен: нужны libglfw3-dev и libx11-dev (sudo apt install libglfw3-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl-dev libcapstone-dev)")
        endif()
    else()
        add_subdirectory(${OPTICRAFT_TRACY_DIR}/profiler ${CMAKE_BINARY_DIR}/tracy-profiler EXCLUDE_FROM_ALL)
    endif()
endif()

# =============== Флаги оптимизации ===============
if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Release>:/O2 /fp:fast>)
else()
    target_compile_options(${PROJECT_NAME} PRIVATE
            $<$<CONFIG:Release>:-O3>
            $<$<CONFIG:RelWithDebInfo>:-O2>)
    if(OPTICRAFT_NATIVE_ARCH)
        target_compile_options(${PROJECT_NAME} PRIVATE -march=native)
    endif()
endif()

# =============== Include directories ===============
target_include_directories(${PROJECT_NAME} PRIVATE
        ${SRC_DIR}                          # для #include "core/..."
        ${CMAKE_CURRENT_SOURCE_DIR}/external/glad/include
        ${CMAKE_CURRENT_SOURCE_DIR}/external/opensimplex
        ${CMAKE_CURRENT_SOURCE_DIR}/external/stb
        ${CMAKE_CURRENT_SOURCE_DIR}/external/cgltf
)

# =============== Библиотеки ===============
find_package(OpenGL REQUIRED)

# GLFW (ищем системную)
find_package(glfw3 REQUIRED QUIET)

find_package(Threads REQUIRED)
if(UNIX AND NOT APPLE)
    find_package(X11 REQUIRED)
endif()

if(OPTICRAFT_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT OPTICRAFT_IPO_OK OUTPUT OPTICRAFT_IPO_LOG)
    if(OPTICRAFT_IPO_OK)
        set_property(TARGET ${PROJECT_NAME} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    else()
        message(WARNING "LTO не поддерживается компилятором: ${OPTICRAFT_IPO_LOG}")
    endif()
endif()

target_link_libraries(${PROJECT_NAME} PRIVATE
        OpenGL::GL
        glfw
        ${X11_LIBRARIES}
        Threads::Threads
        ${CMAKE_DL_LIBS}        # для dlopen (нужен glad на Linux)
)

# =============== Копирование ассетов после сборки ===============
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/assets
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/assets
        COMMENT "Копирование папки assets в директорию сборки"
)

# =============== Финальное сообщение ===============
message(STATUS "✅ OptiCraft configured successfully with modern structure!")

# ======================================================================
# Vulkan backend — incremental replacement for OpenGL. Game voxel data
# feed is wired, production graphics/HUD migration remains unfinished. Keep the existing OptiCraft executable fully unchanged.
# The SDK / compiler are optional, so ordinary OpenGL builds still work.
# ======================================================================
option(OPTICRAFT_VULKAN "Build the Vulkan GPU-world backend library" ON)
add_library(OptiCraft_VulkanCore STATIC
        ${SRC_DIR}/rendering/vulkan/streaming/GpuWorldCore.cpp
        ${SRC_DIR}/rendering/vulkan/visibility/GpuFrustum.cpp
        ${SRC_DIR}/rendering/vulkan/streaming/VulkanChunkStreamPlan.cpp
        ${SRC_DIR}/rendering/vulkan/meshing/GpuMeshTransactions.cpp)
target_compile_features(OptiCraft_VulkanCore PUBLIC cxx_std_20)
target_include_directories(OptiCraft_VulkanCore PUBLIC ${SRC_DIR})

option(OPTICRAFT_VULKAN_CORE_TESTS "Build Vulkan residency/allocator tests" ON)
if(OPTICRAFT_VULKAN_CORE_TESTS)
    add_executable(OptiCraft_Vulkan_Core_Tests
            tools/tests/test_vulkan_world_core.cpp)
    target_link_libraries(OptiCraft_Vulkan_Core_Tests PRIVATE
            OptiCraft_VulkanCore Threads::Threads)
    enable_testing()
    add_test(NAME VulkanWorldCore COMMAND OptiCraft_Vulkan_Core_Tests)
    add_executable(OptiCraft_Vulkan_Stream_Tests
            tools/tests/test_vulkan_chunk_stream.cpp)
    target_link_libraries(OptiCraft_Vulkan_Stream_Tests PRIVATE
            OptiCraft_VulkanCore Threads::Threads)
    add_test(NAME VulkanChunkStream COMMAND OptiCraft_Vulkan_Stream_Tests)
    add_executable(OptiCraft_Vulkan_Mesh_Transactions_Tests tools/tests/test_vulkan_mesh_transactions.cpp)
    target_link_libraries(OptiCraft_Vulkan_Mesh_Transactions_Tests PRIVATE OptiCraft_VulkanCore)
    add_test(NAME VulkanMeshTransactions COMMAND OptiCraft_Vulkan_Mesh_Transactions_Tests)
    add_executable(OptiCraft_Vulkan_World_Policies_Tests tools/tests/test_vulkan_stage75_77.cpp)
    target_compile_features(OptiCraft_Vulkan_World_Policies_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Vulkan_World_Policies_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanWorldPolicies COMMAND OptiCraft_Vulkan_World_Policies_Tests)
    add_executable(OptiCraft_Visual_Distance_Tests tools/tests/test_visual_render_distance.cpp)
    target_compile_features(OptiCraft_Visual_Distance_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Visual_Distance_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanVisualDistance COMMAND OptiCraft_Visual_Distance_Tests)
    add_executable(OptiCraft_Gpu_Owned_Reserve_Tests tools/tests/test_gpu_owned_reserve.cpp)
    target_compile_features(OptiCraft_Gpu_Owned_Reserve_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Gpu_Owned_Reserve_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanGpuOwnedReserve COMMAND OptiCraft_Gpu_Owned_Reserve_Tests)
    add_executable(OptiCraft_Vulkan_Entity_Batch_Tests tools/tests/test_vulkan_stage78_79.cpp ${SRC_DIR}/rendering/vulkan/visibility/GpuFrustum.cpp)
    target_compile_features(OptiCraft_Vulkan_Entity_Batch_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Vulkan_Entity_Batch_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanEntityBatch COMMAND OptiCraft_Vulkan_Entity_Batch_Tests)
    add_executable(OptiCraft_Vulkan_Column_Batch_Tests tools/tests/test_vulkan_stage83_85.cpp)
    target_compile_features(OptiCraft_Vulkan_Column_Batch_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Vulkan_Column_Batch_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanColumnBatch COMMAND OptiCraft_Vulkan_Column_Batch_Tests)

    # Stage169-171: self-contained Vulkan recorder lifetime/command tests.
    # The mock SDK is used intentionally; no physical GPU or Vulkan driver
    # is required for this ABI and fence-contract regression.
    add_executable(OptiCraft_Village_Execution_Tests
            tools/tests/test_vulkan_stage169_execution.cpp
            ${SRC_DIR}/rendering/vulkan/worldgen/villages/VulkanVillageExecutionRuntime.cpp
            ${SRC_DIR}/rendering/vulkan/worldgen/villages/VulkanVillageSamplerRuntime.cpp
            ${SRC_DIR}/rendering/vulkan/core/VulkanDeviceBuffer.cpp)
    target_include_directories(OptiCraft_Village_Execution_Tests PRIVATE
            ${SRC_DIR} tools/tests/fake_vulkan)
    add_test(NAME VulkanVillageExecution COMMAND OptiCraft_Village_Execution_Tests)
    add_executable(OptiCraft_Village_Batch_Tests
            tools/tests/test_vulkan_stage172_batch_plan.cpp)
    target_compile_features(OptiCraft_Village_Batch_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Batch_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanVillageBatch COMMAND OptiCraft_Village_Batch_Tests)
    # Stage173: bounded, owner-thread, low-priority village probe scheduling.
    add_executable(OptiCraft_Village_Streaming_Tests
            tools/tests/test_vulkan_stage173_village_stream.cpp)
    target_compile_features(OptiCraft_Village_Streaming_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Streaming_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanVillageStreaming COMMAND OptiCraft_Village_Streaming_Tests)

    # Stage179: streaming preview must never adopt a snapshot from a
    # neighboring village cell, including the negative coordinate boundary.
    add_executable(OptiCraft_Village_Preview_Target_Tests
            tools/tests/test_vulkan_stage179_village_target.cpp)
    target_compile_features(OptiCraft_Village_Preview_Target_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Preview_Target_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanVillagePreviewTarget COMMAND OptiCraft_Village_Preview_Target_Tests)

    # Stage181: independent CPU-oracle packing and exact coordinate/ticket/epoch guards.
    add_executable(OptiCraft_Village_Cpu_Reference_Tests
            tools/tests/test_vulkan_stage181_reference.cpp)
    target_compile_features(OptiCraft_Village_Cpu_Reference_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Cpu_Reference_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanVillageCpuReference COMMAND OptiCraft_Village_Cpu_Reference_Tests)

    # Stage187: exact GPU audit footprint / neighbor light invalidation and
    # fail-closed CPU/GPU publication preflight (no Vulkan dependency).
    add_executable(OptiCraft_Village_Change_Propagation_Tests
            tools/tests/test_vulkan_stage187_change_propagation.cpp)
    target_compile_features(OptiCraft_Village_Change_Propagation_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Change_Propagation_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanVillageChangePropagation COMMAND OptiCraft_Village_Change_Propagation_Tests)

    # Stage190: bounded neighbour invalidation plans for audited GPU edits.
    add_executable(OptiCraft_Village_Change_Plan_Tests
            tools/tests/test_vulkan_stage190_change_plan.cpp)
    target_compile_features(OptiCraft_Village_Change_Plan_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Change_Plan_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanVillageChangePlan COMMAND OptiCraft_Village_Change_Plan_Tests)

    # Stage192-194: replay-safe, claim/ticket/epoch-bound GPU village publication
    # transactions. No Vulkan or OpenGL runtime is needed for this proof test.
    add_executable(OptiCraft_Village_Publication_Transaction_Tests
            tools/tests/test_vulkan_stage192_publication_transaction.cpp)
    target_compile_features(OptiCraft_Village_Publication_Transaction_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Publication_Transaction_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanVillagePublicationTransaction COMMAND OptiCraft_Village_Publication_Transaction_Tests)

    # Stage195: no stale village probe may survive a changed chunk halo,
    # upper sky occluder, stream revision gap or foreign dimension.
    add_executable(OptiCraft_Village_Readback_Proof_Tests
        tools/tests/test_vulkan_stage199_readback_proof.cpp)
    target_compile_features(OptiCraft_Village_Readback_Proof_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Readback_Proof_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanVillageReadbackProof COMMAND OptiCraft_Village_Readback_Proof_Tests)

    add_executable(OptiCraft_Village_Source_Validity_Tests
            tools/tests/test_vulkan_stage195_source_validity.cpp)
    target_compile_features(OptiCraft_Village_Source_Validity_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Source_Validity_Tests PRIVATE ${SRC_DIR})
    add_test(NAME VulkanVillageSourceValidity COMMAND OptiCraft_Village_Source_Validity_Tests)

    # Stage176: immutable real .struct catalog and exact GPU recorder/fence ABI.
    add_executable(OptiCraft_Village_Overlay_Catalog_Tests
            tools/tests/test_vulkan_stage176_overlay_catalog.cpp
            ${SRC_DIR}/world/generation/Gpu_Village_Overlay_Catalog.cpp
            ${SRC_DIR}/world/generation/Structure_Pack.cpp)
    target_compile_features(OptiCraft_Village_Overlay_Catalog_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Overlay_Catalog_Tests PRIVATE
            tools/tests/village_overlay_stub ${SRC_DIR})
    add_test(NAME VulkanVillageOverlayCatalog COMMAND OptiCraft_Village_Overlay_Catalog_Tests)
    set_tests_properties(VulkanVillageOverlayCatalog PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

    add_executable(OptiCraft_Village_Overlay_Recorder_Tests
            tools/tests/test_vulkan_stage176_overlay_recorder.cpp
            ${SRC_DIR}/rendering/vulkan/worldgen/villages/VulkanVillageOverlayRuntime.cpp
            ${SRC_DIR}/rendering/vulkan/worldgen/villages/VulkanVillageExecutionRuntime.cpp
            ${SRC_DIR}/rendering/vulkan/worldgen/villages/VulkanVillageSamplerRuntime.cpp
            ${SRC_DIR}/rendering/vulkan/core/VulkanDeviceBuffer.cpp)
    target_compile_features(OptiCraft_Village_Overlay_Recorder_Tests PRIVATE cxx_std_20)
    target_include_directories(OptiCraft_Village_Overlay_Recorder_Tests PRIVATE
            tools/tests/fake_vulkan ${SRC_DIR})
    add_test(NAME VulkanVillageOverlayRecorder COMMAND OptiCraft_Village_Overlay_Recorder_Tests)
endif()

if(OPTICRAFT_VULKAN)
    find_package(Vulkan QUIET)
    if(Vulkan_FOUND)
        # Window/WSI is an independent library: the runnable smoke test does not
        # require compiling any compute shader or linking incomplete chunk pipelines.
        add_library(OptiCraft_VulkanWindow STATIC
                ${SRC_DIR}/rendering/vulkan/core/VulkanFrameRuntime.cpp)
        target_include_directories(OptiCraft_VulkanWindow PUBLIC ${SRC_DIR})
        target_link_libraries(OptiCraft_VulkanWindow PUBLIC Vulkan::Vulkan glfw Threads::Threads)

        add_library(OptiCraft_VulkanBackend STATIC
                ${SRC_DIR}/rendering/vulkan/rendering/VulkanVoxelPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/visibility/VulkanGpuCuller.cpp
                ${SRC_DIR}/rendering/vulkan/meshing/VulkanGpuMesher.cpp
                ${SRC_DIR}/rendering/vulkan/lighting/VulkanResidentLight.cpp
                ${SRC_DIR}/rendering/vulkan/meshing/VulkanChunkMeshing.cpp
                ${SRC_DIR}/rendering/vulkan/rendering/VulkanOpaqueMaterialPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/rendering/VulkanLiveWorldRenderer.cpp
                ${SRC_DIR}/rendering/vulkan/ui/VulkanMinimap.cpp
                ${SRC_DIR}/rendering/vulkan/visibility/VulkanHiZ.cpp
                ${SRC_DIR}/rendering/vulkan/visibility/VulkanAlphaSort.cpp
                ${SRC_DIR}/rendering/vulkan/core/VulkanGameMirror.cpp
                ${SRC_DIR}/rendering/vulkan/ui/VulkanUiPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/ui/VulkanVignettePipeline.cpp
                ${SRC_DIR}/rendering/vulkan/ui/VulkanSkyPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/entities/VulkanItemPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/entities/VulkanEntityPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/core/VulkanDeviceBuffer.cpp
                ${SRC_DIR}/rendering/vulkan/worldgen/VulkanColumnMaterialRuntime.cpp
                ${SRC_DIR}/rendering/vulkan/worldgen/VulkanRegionalWorldgen.cpp
                ${SRC_DIR}/rendering/vulkan/worldgen/villages/VulkanVillageTileRuntime.cpp
                ${SRC_DIR}/rendering/vulkan/worldgen/villages/VulkanVillageSamplerRuntime.cpp
                ${SRC_DIR}/rendering/vulkan/worldgen/villages/VulkanVillageExecutionRuntime.cpp
                ${SRC_DIR}/rendering/vulkan/worldgen/villages/VulkanVillageOverlayRuntime.cpp
                ${SRC_DIR}/world/generation/Gpu_Village_Overlay_Catalog.cpp
                ${SRC_DIR}/rendering/vulkan/resources/VulkanMaterialTables.cpp
                ${SRC_DIR}/rendering/vulkan/resources/VulkanBlockAtlas.cpp
                ${SRC_DIR}/rendering/vulkan/streaming/VulkanChunkStreamGpu.cpp
                ${SRC_DIR}/rendering/vulkan/streaming/ChunkGpuExport.cpp
                ${SRC_DIR}/rendering/vulkan/resources/VulkanBlockCatalog.cpp
                ${SRC_DIR}/rendering/vulkan/meshing/VulkanMiscMesher.cpp
                ${SRC_DIR}/rendering/vulkan/rendering/VulkanMiscPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/rendering/VulkanParallelDraw.cpp)
        target_include_directories(OptiCraft_VulkanBackend PUBLIC ${SRC_DIR}
                PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/external/stb ${CMAKE_CURRENT_SOURCE_DIR}/external/opensimplex)
        target_link_libraries(OptiCraft_VulkanBackend PUBLIC OptiCraft_VulkanWindow
                OptiCraft_VulkanCore)

        # Runnable Vulkan surface/device/swapchain/frame submission test.
        # The production OpenGL Game is left unchanged until all block shapes render.
        add_executable(OptiCraft_Vulkan
                ${SRC_DIR}/rendering/vulkan/core/VulkanProbe.cpp)
        target_link_libraries(OptiCraft_Vulkan PRIVATE OptiCraft_VulkanWindow)

        # Shader compilation is done once at build time, NEVER at runtime.
        find_program(OPTICRAFT_GLSLANG_VALIDATOR glslangValidator)
        if(OPTICRAFT_GLSLANG_VALIDATOR)
            set(OC_VK_SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets/vulkan_shaders")
            set(OC_VK_SPV_DIR "${CMAKE_CURRENT_BINARY_DIR}/assets/vulkan_shaders")
            find_package(Python3 COMPONENTS Interpreter REQUIRED)
            set(OC_VK_SPVS)
            foreach(shader
                    worldgen_dimension.comp
                    worldgen_village_cells.comp worldgen_village_probe_plan.comp worldgen_village_probe_resolve.comp worldgen_village_layout_atlas.comp worldgen_village_compose_local.comp worldgen_decor_trees.comp worldgen_decor_glowwood.comp worldgen_decor_scene.comp worldgen_decor_columns.comp worldgen_decor_rivers.comp worldgen_decor_cave_stamps.comp worldgen_decor_cave_prepare.comp worldgen_decor_cave_carve.comp worldgen_decor_cave_resolve.comp worldgen_ocean_columns.comp worldgen_flora_columns.comp worldgen_sky_columns.comp worldgen_sky_decor.comp worldgen_sky_apply.comp worldgen_river_smooth_fp32.comp worldgen_cave_prepare.comp worldgen_cave_carve_generated.comp worldgen_region_height.comp worldgen_river_graph.comp worldgen_cave_stamps.comp worldgen_climate.comp worldgen_terrain.comp worldgen_layers.comp worldgen_layer_merge.comp worldgen_cave_carve.comp worldgen_cave_resolve.comp worldgen_cave_pack.comp worldgen_cave_batch_carve.comp worldgen_cave_batch_resolve.comp worldgen_cave_batch_pack.comp worldgen_river_height.comp worldgen_river_smooth.comp worldgen_river_resolve.comp worldgen_river_profile.comp worldgen_river_pack.comp worldgen_river_compact_resolve.comp worldgen_river_compact_profile.comp worldgen_river_column_resolve.comp worldgen_river_column_merge.comp worldgen_material_input.comp worldgen_cave_batch_column_pack.comp worldgen_cave_column_merge.comp worldgen_material.comp worldgen_template_overlay.comp worldgen_tree_select.comp worldgen_tree_compact.comp worldgen_village_layout.comp worldgen_village_sites.comp worldgen_village_compact.comp worldgen_village_tile_pack.comp worldgen_village_sites_sample.comp worldgen_village_layout_sample.comp worldgen_village_result_count.comp worldgen_village_result_offsets.comp worldgen_village_result_emit.comp worldgen_village_overlay_filter.comp worldgen_village_overlay_tile_bins.comp worldgen_village_overlay_apply.comp worldgen_village_snapshot_compare.comp worldgen_village_snapshot_audit.comp worldgen_overlay.comp worldgen_light_propagate.comp worldgen_light_resident.comp voxel_misc_count.comp voxel_misc_emit.comp
                    voxel_misc.vert voxel_misc.frag
                    voxel_textured.vert voxel_textured.frag
                    minimap_surface.comp voxel_count.comp voxel_emit.comp voxel_finalize.comp
                    voxel_publish.comp voxel_cull.comp voxel_misc_cull.comp voxel_hiz.comp voxel_alpha_sort.comp
                    voxel_debug.vert voxel_debug.frag ui.vert ui.frag vignette.vert vignette.frag sky.frag item.vert item.frag entity.vert entity.frag)
                set(input "${OC_VK_SHADER_DIR}/${shader}")
                set(output "${OC_VK_SPV_DIR}/${shader}.spv")
                if(shader STREQUAL "worldgen_dimension.comp")
                    add_custom_command(OUTPUT "${output}"
                        COMMAND ${CMAKE_COMMAND} -E make_directory "${OC_VK_SPV_DIR}"
                        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/compile_dimension_shader.py"
                            "${OPTICRAFT_GLSLANG_VALIDATOR}" "${input}" "${output}"
                        DEPENDS "${input}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/compile_dimension_shader.py"
                        VERBATIM)
                else()
                add_custom_command(OUTPUT "${output}"
                        COMMAND ${CMAKE_COMMAND} -E make_directory "${OC_VK_SPV_DIR}"
                        COMMAND ${OPTICRAFT_GLSLANG_VALIDATOR} -V --target-env vulkan1.2
                            "-I${OC_VK_SHADER_DIR}" -o "${output}" "${input}"
                        DEPENDS "${input}" "${OC_VK_SHADER_DIR}/voxel_row_runs.glsl"
                            "${OC_VK_SHADER_DIR}/mesher_common.glsl"
                            "${OC_VK_SHADER_DIR}/voxel_misc_common.glsl"
                            "${OC_VK_SHADER_DIR}/dynamic_light.glsl"
                            "${OC_VK_SHADER_DIR}/voxel_address.glsl"
                        VERBATIM)
                endif()
                list(APPEND OC_VK_SPVS "${output}")
            endforeach()
            add_custom_target(OptiCraft_Vulkan_Shaders DEPENDS ${OC_VK_SPVS})
            add_dependencies(OptiCraft_VulkanBackend OptiCraft_Vulkan_Shaders)
            option(OPTICRAFT_VULKAN_DEVICE_TESTS "Run tests requiring a Vulkan compute device" OFF)
            if(OPTICRAFT_VULKAN_DEVICE_TESTS)
                enable_testing()
                add_executable(OptiCraft_Vulkan_Minimap_Device_Tests tools/tests/test_vulkan_minimap_device.cpp)
                target_link_libraries(OptiCraft_Vulkan_Minimap_Device_Tests PRIVATE OptiCraft_VulkanBackend)
                add_test(NAME VulkanMinimapDevice COMMAND OptiCraft_Vulkan_Minimap_Device_Tests "${OC_VK_SPV_DIR}/minimap_surface.comp.spv")
                set_tests_properties(VulkanMinimapDevice PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
                add_executable(OptiCraft_Vulkan_Column_Device_Tests tools/tests/test_vulkan_column_device.cpp)
                target_link_libraries(OptiCraft_Vulkan_Column_Device_Tests PRIVATE OptiCraft_VulkanBackend)
                target_include_directories(OptiCraft_Vulkan_Column_Device_Tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/external/opensimplex)
                add_test(NAME VulkanColumnDevice COMMAND OptiCraft_Vulkan_Column_Device_Tests "${OC_VK_SPV_DIR}")
                set_tests_properties(VulkanColumnDevice PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
                add_executable(OptiCraft_Vulkan_Regional_Device_Tests tools/tests/test_vulkan_regional_device.cpp)
                target_link_libraries(OptiCraft_Vulkan_Regional_Device_Tests PRIVATE OptiCraft_VulkanBackend)
                target_include_directories(OptiCraft_Vulkan_Regional_Device_Tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/external/opensimplex)
                add_test(NAME VulkanRegionalDevice COMMAND OptiCraft_Vulkan_Regional_Device_Tests "${OC_VK_SPV_DIR}")
                set_tests_properties(VulkanRegionalDevice PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
                # Host-side regression: autonomous preparation may emit GPU
                # owners, but must never query CPU procedural decorations.
                find_package(Python3 COMPONENTS Interpreter QUIET)
                if(Python3_Interpreter_FOUND)
                    add_test(NAME WorldgenNativeSceneHost
                        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/test_native_scene_host.py")
                    set_tests_properties(WorldgenNativeSceneHost PROPERTIES TIMEOUT 60)
                endif()


            endif()

            # Link the real Game to the Vulkan world-frame consumer only when
            # the full SDK and shader compiler are available. The existing
            # Primary Vulkan world/UI path; legacy GL resource context and fallback remain.
            target_link_libraries(${PROJECT_NAME} PRIVATE OptiCraft_VulkanBackend)
            target_sources(${PROJECT_NAME} PRIVATE ${SRC_DIR}/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp)
            target_compile_definitions(${PROJECT_NAME} PRIVATE OPTICRAFT_VULKAN_GAME_MIRROR=1 OPTICRAFT_VULKAN_SHADER_DIR=\"${OC_VK_SPV_DIR}\")
            target_compile_definitions(OptiCraft_VulkanBackend PRIVATE OPTICRAFT_VULKAN_SHADER_DIR=\"${OC_VK_SPV_DIR}\")
            add_dependencies(${PROJECT_NAME} OptiCraft_Vulkan_Shaders)
            message(STATUS "Vulkan backend: core/compute library and shaders enabled")
        else()
            message(WARNING "Vulkan SDK present, but glslangValidator absent. Install glslang-tools to compile Vulkan shaders")
        endif()
    else()
        message(STATUS "Vulkan SDK not found: core built, Vulkan compute backend skipped")
    endif()
endif()

# The game stream adapter consumes pure core serialization, not Vulkan API
# calls. Keep its code available even when no Vulkan SDK is installed.
target_link_libraries(${PROJECT_NAME} PRIVATE OptiCraft_VulkanCore)

# Test assertions contain setup calls in existing transaction tests. Keep them
# active in the optimized audit profile; production targets retain NDEBUG.
get_property(OC_LOCAL_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(oc_target IN LISTS OC_LOCAL_TARGETS)
    if(oc_target MATCHES "_Tests$")
        if(MSVC)
            target_compile_options(${oc_target} PRIVATE /UNDEBUG)
        else()
            target_compile_options(${oc_target} PRIVATE -UNDEBUG)
        endif()
    endif()
endforeach()

# Детерминизм региональных подземелий, связность, чанковые границы и лут.
# Separate self-contained planner regression for abandoned mines.
add_executable(OptiCraft_Mine_Plan_Tests
    tools/tests/mine_plan_smoke.cpp
    ${SRC_DIR}/world/structures/Mine_Layout.cpp)
target_include_directories(OptiCraft_Mine_Plan_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Mine_Plan_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Mine_Plan_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME MineLayoutAndLoot COMMAND OptiCraft_Mine_Plan_Tests)

add_executable(OptiCraft_Mine_Overlay_Tests
    tools/tests/mine_overlay_smoke.cpp
    ${SRC_DIR}/world/structures/Mine_Layout.cpp)
target_include_directories(OptiCraft_Mine_Overlay_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Mine_Overlay_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Mine_Overlay_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME MineCpuNativeOverlay COMMAND OptiCraft_Mine_Overlay_Tests)

add_executable(OptiCraft_Dungeon_Plan_Tests
    tools/tests/dungeon_plan_smoke.cpp
    ${SRC_DIR}/world/structures/Dungeon_Layout.cpp)
target_include_directories(OptiCraft_Dungeon_Plan_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Dungeon_Plan_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Dungeon_Plan_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
enable_testing()
add_test(NAME DungeonLayoutAndLoot COMMAND OptiCraft_Dungeon_Plan_Tests)
add_executable(OptiCraft_Dungeon_Overlay_Tests tools/tests/dungeon_overlay_smoke.cpp)
target_include_directories(OptiCraft_Dungeon_Overlay_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Dungeon_Overlay_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Dungeon_Overlay_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME DungeonOverlayParity COMMAND OptiCraft_Dungeon_Overlay_Tests)

# CPU-only AI regression; independent of the graphics backend.
option(OPTICRAFT_MOB_AI_TESTS "Build bounded combat and spatial AI tests" ON)
if(OPTICRAFT_MOB_AI_TESTS)
    enable_testing()
    add_executable(OptiCraft_Mob_AI_Tests tools/tests/test_adaptive_mob_ai.cpp)
    target_include_directories(OptiCraft_Mob_AI_Tests PRIVATE ${SRC_DIR})
    add_test(NAME MobAdaptiveAI COMMAND OptiCraft_Mob_AI_Tests)
endif()

add_executable(OptiCraft_Audio_Tests EXCLUDE_FROM_ALL tools/tests/test_world_audio.cpp ${SRC_DIR}/audio/WorldAudio.cpp)
target_include_directories(OptiCraft_Audio_Tests PRIVATE ${SRC_DIR})
target_link_libraries(OptiCraft_Audio_Tests PRIVATE ${CMAKE_DL_LIBS})
# Keep test assertions active even for Release.
if(MSVC)
    target_compile_options(OptiCraft_Audio_Tests PRIVATE /UNDEBUG)
else()
    target_compile_options(OptiCraft_Audio_Tests PRIVATE -UNDEBUG)
endif()

add_executable(OptiCraft_Acoustics_Tests EXCLUDE_FROM_ALL tools/tests/test_audio_acoustics.cpp ${SRC_DIR}/audio/WorldAudio.cpp)
target_include_directories(OptiCraft_Acoustics_Tests PRIVATE ${SRC_DIR})
target_link_libraries(OptiCraft_Acoustics_Tests PRIVATE ${CMAKE_DL_LIBS})
if(MSVC)
    target_compile_options(OptiCraft_Acoustics_Tests PRIVATE /UNDEBUG)
else()
    target_compile_options(OptiCraft_Acoustics_Tests PRIVATE -UNDEBUG)
endif()

# Regional persistence and environment regression; CPU-only, no graphics context.
add_executable(OptiCraft_Wild_Mob_Tests EXCLUDE_FROM_ALL
    tools/tests/test_wild_mob_save.cpp ${SRC_DIR}/entities/effects/Status_Effects.cpp)
target_include_directories(OptiCraft_Wild_Mob_Tests PRIVATE ${SRC_DIR})
if(MSVC)
    target_compile_options(OptiCraft_Wild_Mob_Tests PRIVATE /UNDEBUG)
else()
    target_compile_options(OptiCraft_Wild_Mob_Tests PRIVATE -UNDEBUG)
endif()

# Surface sanctuaries and ruins: deterministic layouts, accessibility and
# exact CPU/native GPU command parity without a hardware Vulkan dependency.
add_executable(OptiCraft_Temple_Plan_Tests
    tools/tests/temple_plan_smoke.cpp
    ${SRC_DIR}/world/structures/Temple_Layout.cpp)
target_include_directories(OptiCraft_Temple_Plan_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Temple_Plan_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Temple_Plan_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME TempleLayoutAndLoot COMMAND OptiCraft_Temple_Plan_Tests)

add_executable(OptiCraft_Temple_Overlay_Tests
    tools/tests/temple_overlay_smoke.cpp
    ${SRC_DIR}/world/structures/Temple_Layout.cpp)
target_include_directories(OptiCraft_Temple_Overlay_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Temple_Overlay_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Temple_Overlay_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME TempleCpuNativeOverlay COMMAND OptiCraft_Temple_Overlay_Tests)

# Deep-water observatories and flooded ruins: deterministic sealed interiors,
# 3D clipping and structural CPU/native GPU overlay equivalence.
add_executable(OptiCraft_Ocean_Plan_Tests
    tools/tests/ocean_plan_smoke.cpp
    ${SRC_DIR}/world/structures/Ocean_Layout.cpp)
target_include_directories(OptiCraft_Ocean_Plan_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Ocean_Plan_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Ocean_Plan_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME OceanLayoutAndLoot COMMAND OptiCraft_Ocean_Plan_Tests)

add_executable(OptiCraft_Ocean_Overlay_Tests
    tools/tests/ocean_overlay_smoke.cpp
    ${SRC_DIR}/world/structures/Ocean_Layout.cpp)
target_include_directories(OptiCraft_Ocean_Overlay_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Ocean_Overlay_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Ocean_Overlay_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME OceanCpuNativeOverlay COMMAND OptiCraft_Ocean_Overlay_Tests)

# Fortress generation: deterministic geometry, regional placement, tile index.
add_executable(OptiCraft_Fortress_Plan_Tests
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/fortress_plan_smoke.cpp
    ${SRC_DIR}/world/structures/Fortress_Layout.cpp)
target_include_directories(OptiCraft_Fortress_Plan_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Fortress_Plan_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Fortress_Plan_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME FortressLayoutAndRegions COMMAND OptiCraft_Fortress_Plan_Tests)

# Fortress three-dimensional avatar navigation and repeatable chest loot.
add_executable(OptiCraft_Fortress_Navigation_Tests
    tools/tests/fortress_navigation_smoke.cpp
    ${SRC_DIR}/world/structures/Fortress_Layout.cpp)
target_include_directories(OptiCraft_Fortress_Navigation_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Fortress_Navigation_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Fortress_Navigation_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME FortressNavigationAndLoot COMMAND OptiCraft_Fortress_Navigation_Tests)

# Fortress CPU/native overlay parity across X/Y/Z chunk boundaries.
add_executable(OptiCraft_Fortress_Overlay_Tests
    tools/tests/fortress_overlay_smoke.cpp
    ${SRC_DIR}/world/structures/Fortress_Layout.cpp)
target_include_directories(OptiCraft_Fortress_Overlay_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Fortress_Overlay_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Fortress_Overlay_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME FortressCpuNativeOverlay COMMAND OptiCraft_Fortress_Overlay_Tests)

# Rift (formerly End): 300-block central island and 1000-block empty belt.
add_executable(OptiCraft_Rift_Island_Tests tools/tests/rift_island_smoke.cpp)
target_include_directories(OptiCraft_Rift_Island_Tests PRIVATE ${SRC_DIR})
target_compile_options(OptiCraft_Rift_Island_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME RiftIslandGeometry COMMAND OptiCraft_Rift_Island_Tests)

# Public naming/command alias must not change existing End save namespaces.
add_executable(OptiCraft_Rift_Naming_Tests
    tools/tests/rift_dimension_name_smoke.cpp
    ${SRC_DIR}/world/dimensions/Dimension.cpp
    ${SRC_DIR}/utils/text/Json.cpp
    ${SRC_DIR}/utils/binary/Binary_Json.cpp)
target_include_directories(OptiCraft_Rift_Naming_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Rift_Naming_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Rift_Naming_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME RiftNamingAndLegacyStorage COMMAND OptiCraft_Rift_Naming_Tests)

# Nether: five material biomes, deterministic multi-chunk architecture and loot.
add_executable(OptiCraft_Nether_Biomes_Tests tools/tests/nether_biomes_smoke.cpp)
target_include_directories(OptiCraft_Nether_Biomes_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Nether_Biomes_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Nether_Biomes_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME NetherFiveBiomes COMMAND OptiCraft_Nether_Biomes_Tests)

add_executable(OptiCraft_Nether_Structures_Tests tools/tests/nether_structures_smoke.cpp)
target_include_directories(OptiCraft_Nether_Structures_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Nether_Structures_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Nether_Structures_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME NetherStructuresAndLoot COMMAND OptiCraft_Nether_Structures_Tests)

# Nether fauna: unique habitats and backward-compatible wild mob save records.
add_executable(OptiCraft_Nether_Fauna_Tests tools/tests/nether_fauna_smoke.cpp)
target_include_directories(OptiCraft_Nether_Fauna_Tests PRIVATE ${SRC_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/external/glad/include
    ${CMAKE_CURRENT_SOURCE_DIR}/external/stb
    ${CMAKE_CURRENT_SOURCE_DIR}/external/cgltf
    ${CMAKE_CURRENT_SOURCE_DIR}/external/opensimplex)
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Nether_Fauna_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Nether_Fauna_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME NetherFaunaHabitatAndPersistence COMMAND OptiCraft_Nether_Fauna_Tests)

# Validate all original animated Nether GLB assets with the game's cgltf parser.
add_executable(OptiCraft_Nether_Fauna_Glb_Tests tools/tests/nether_fauna_glb_smoke.cpp)
target_include_directories(OptiCraft_Nether_Fauna_Glb_Tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/external/cgltf)
add_test(NAME NetherFaunaAnimatedModels COMMAND OptiCraft_Nether_Fauna_Glb_Tests)
set_tests_properties(NetherFaunaAnimatedModels PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

# First-pass Overworld cave enlargement: common FP32 cave producer and deep joins.
add_executable(OptiCraft_Cave_Megahalls_Tests
    tools/tests/cave_megahalls_smoke.cpp
    ${SRC_DIR}/world/generation/Cave_Network.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/external/opensimplex/OpenSimplex2S.c)
target_include_directories(OptiCraft_Cave_Megahalls_Tests PRIVATE
    ${SRC_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/external/opensimplex)
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Cave_Megahalls_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Cave_Megahalls_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME CaveMegahallsDeterminismAndConnectivity COMMAND OptiCraft_Cave_Megahalls_Tests)

# LXIX: Physics split, granular blocks, two-cell beds and falling primed TNT.
add_executable(OptiCraft_Falling_Bed_Tests tools/tests/falling_beds_smoke.cpp)
target_include_directories(OptiCraft_Falling_Bed_Tests PRIVATE ${SRC_DIR})
if(CMAKE_INCLUDE_PATH)
    target_include_directories(OptiCraft_Falling_Bed_Tests SYSTEM PRIVATE ${CMAKE_INCLUDE_PATH})
endif()
target_compile_options(OptiCraft_Falling_Bed_Tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
add_test(NAME FallingBlocksBedsAndTnt COMMAND OptiCraft_Falling_Bed_Tests)

# Minimal guard against accidental regressions to the old flat Vulkan source tree.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME VulkanSourceLayout
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/test_vulkan_source_layout.py")
endif()
