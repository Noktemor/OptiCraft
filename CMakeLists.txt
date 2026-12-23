cmake_minimum_required(VERSION 3.16)
# VERSION — единый источник имени выпуска в сборке, HUD и Vulkan.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" OPTICRAFT_RELEASE LIMIT_COUNT 1)
project(OptiCraft VERSION "${OPTICRAFT_RELEASE}")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/OptiCraft_Version.h.in"
               "${CMAKE_CURRENT_BINARY_DIR}/generated/OptiCraft_Version.h" @ONLY)
set_property(SOURCE src/hud/Hud.cpp src/rendering/vulkan/core/VulkanFrameRuntime.cpp
             APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/generated")

option(OPTICRAFT_WORLDGEN_PARITY_AUDIT "Compare every GPU-generated chunk with CPU and count mismatches" OFF)
# Release never contains the CPU oracle, even if a stale cache enables the option.
add_compile_definitions($<$<AND:$<BOOL:${OPTICRAFT_WORLDGEN_PARITY_AUDIT}>,$<NOT:$<CONFIG:Release>>>:OPTICRAFT_WORLDGEN_PARITY_AUDIT=1>)

# =============== Настройки ===============
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# GLM 1.x requires explicit opt-in for GTX (quaternion and matrix_decompose).
# All C++ targets, including the standalone animation tests, must see the
# same contract before their first GLM include. No system-header edits.
add_compile_definitions($<$<COMPILE_LANGUAGE:CXX>:GLM_ENABLE_EXPERIMENTAL>)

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
        ${SRC_DIR}/world/generation/Ridge_Climate_Row.cpp
        ${SRC_DIR}/world/generation/Ridge_Ore_Row.cpp
        main.cpp

        # commands
        ${SRC_DIR}/commands/Command_System.cpp

        # core
        ${SRC_DIR}/core/app/Application.cpp
        ${SRC_DIR}/core/game/Game.cpp
        ${SRC_DIR}/core/game/Game_Input.cpp
        ${SRC_DIR}/core/game/Game_Book.cpp
        ${SRC_DIR}/core/game/Game_Settings.cpp
        ${SRC_DIR}/core/game/Game_World.cpp
        ${SRC_DIR}/core/game/Game_Panels.cpp
        ${SRC_DIR}/core/game/Game_Ticks.cpp
        ${SRC_DIR}/core/game/Game_Thunder.cpp
        ${SRC_DIR}/core/game/Game_Frame.cpp
        ${SRC_DIR}/rendering/vulkan/streaming/Vulkan_Chunk_Capture.cpp
        ${SRC_DIR}/world/storage/World_Autosave.cpp
        ${SRC_DIR}/world/blocks/World_Container_Binding.cpp
        ${SRC_DIR}/rendering/vulkan/core/Vulkan_Frame_Telemetry.cpp
        ${SRC_DIR}/entities/player/Player_Actions.cpp
        ${SRC_DIR}/core/game/Game_Player.cpp
        ${SRC_DIR}/core/game/Game_Render.cpp
        ${SRC_DIR}/core/game/Game_Expeditions.cpp
        ${SRC_DIR}/core/game/Game_Commands.cpp
        ${SRC_DIR}/world/portals/Portal_Transit.cpp
        ${SRC_DIR}/core/game/Game_Dimensions.cpp
        ${SRC_DIR}/core/game/Game_Chat.cpp
        ${SRC_DIR}/core/game/Game_Options.cpp
        ${SRC_DIR}/core/game/World_Ambience.cpp
        ${SRC_DIR}/core/game/World_Catalog.cpp
        ${SRC_DIR}/core/game/World_Session.cpp
        ${SRC_DIR}/core/game/Hud_Item_Slot.cpp
        ${SRC_DIR}/audio/WorldAudio.cpp
        ${SRC_DIR}/core/game/Day_Night_Cycle.cpp
        ${SRC_DIR}/core/game/Weather_Cycle.cpp
        ${SRC_DIR}/core/game/Tick.cpp
        ${SRC_DIR}/mobs/Boss.cpp
        ${SRC_DIR}/mobs/Boss_Wave_Effect.cpp
        ${SRC_DIR}/mobs/Knight_Ai.cpp
        ${SRC_DIR}/mobs/Knight_Death_Sequence.cpp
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
        ${SRC_DIR}/world/lighting/Light_System.cpp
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
        ${SRC_DIR}/mobs/Cold_Family.cpp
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
        src/entities/effects/Ember_Arrow.cpp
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
# Isolated developer benchmark; normal player movement never includes this hook.
option(OPTICRAFT_ORGASM_HARDWARE_PROBE "Compile the opt-in hardware stress flight probe" OFF)
if(OPTICRAFT_ORGASM_HARDWARE_PROBE)
    set_property(SOURCE "${SRC_DIR}/entities/player/Player.cpp" APPEND PROPERTY COMPILE_DEFINITIONS OPTICRAFT_ORGASM_HARDWARE_PROBE=1)
endif()


# Общий расчёт траекторий из OptiAnim. Рендер и симуляция остаются независимыми.
add_subdirectory(external/optianim)
target_link_libraries(${PROJECT_NAME} PRIVATE OptiAnim::OptiAnim)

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
    # The continuous Tracy mode buffers every event while waiting for a viewer.
    # Record on connection so running normally does not retain an idle trace.
    target_compile_definitions(${PROJECT_NAME} PRIVATE TRACY_ENABLE TRACY_ON_DEMAND)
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

# Keep SIMD lanes and isolated scalar queries on the same rounding contract.
if(MSVC)
    set_property(SOURCE src/world/generation/Ridge_Ore_Row.cpp src/world/generation/Ridge_Climate_Row.cpp APPEND PROPERTY COMPILE_OPTIONS /fp:strict)
else()
    set_property(SOURCE src/world/generation/Ridge_Ore_Row.cpp src/world/generation/Ridge_Climate_Row.cpp APPEND PROPERTY COMPILE_OPTIONS -ffp-contract=off)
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
        # copy_directory does not prune an older build's obsolete source atlas.
        COMMAND ${CMAKE_COMMAND} -E rm -rf
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/assets/texture/vanilla_plus_sources
        COMMENT "Копирование папки assets в директорию сборки"
)

# =============== Финальное сообщение ===============
message(STATUS "✅ OptiCraft configured successfully with modern structure!")

# ======================================================================
# Vulkan backend. The main OptiCraft target selects Vulkan or OpenGL at runtime.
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


if(OPTICRAFT_VULKAN)
    find_package(Vulkan QUIET)
    if(Vulkan_FOUND)
        # Window/WSI library shared by the Vulkan backend.
        add_library(OptiCraft_VulkanWindow STATIC
                ${SRC_DIR}/rendering/vulkan/core/VulkanFrameRuntime.cpp)
        target_include_directories(OptiCraft_VulkanWindow PUBLIC ${SRC_DIR})
        target_link_libraries(OptiCraft_VulkanWindow PUBLIC Vulkan::Vulkan glfw Threads::Threads)

        add_library(OptiCraft_VulkanBackend STATIC
                ${SRC_DIR}/rendering/vulkan/rendering/VulkanVoxelPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/visibility/VulkanGpuCuller.cpp
                ${SRC_DIR}/rendering/vulkan/meshing/VulkanGpuMesher.cpp
                ${SRC_DIR}/rendering/vulkan/meshing/VulkanChunkMeshing.cpp
                ${SRC_DIR}/rendering/vulkan/rendering/VulkanOpaqueMaterialPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/rendering/VulkanLiveWorldRenderer.cpp
                ${SRC_DIR}/rendering/vulkan/ui/VulkanMinimap.cpp
                ${SRC_DIR}/rendering/vulkan/visibility/VulkanHiZ.cpp
                ${SRC_DIR}/rendering/vulkan/visibility/VulkanAlphaSort.cpp
                ${SRC_DIR}/rendering/vulkan/core/VulkanGameMirror.cpp
                ${SRC_DIR}/rendering/vulkan/ui/VulkanUiPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/ui/VulkanVignettePipeline.cpp
                ${SRC_DIR}/rendering/vulkan/ui/VulkanPostPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/ui/VulkanSkyPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/entities/VulkanItemPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/entities/VulkanEntityPipeline.cpp
                ${SRC_DIR}/rendering/vulkan/core/VulkanDeviceBuffer.cpp
                ${SRC_DIR}/rendering/vulkan/worldgen/VulkanColumnMaterialRuntime.cpp
                ${SRC_DIR}/rendering/vulkan/worldgen/VulkanRegionalWorldgen.cpp
                ${SRC_DIR}/rendering/vulkan/worldgen/VulkanRidgeHeightBatch.cpp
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

        # Shader compilation is done once at build time, NEVER at runtime.
        find_program(OPTICRAFT_GLSLANG_VALIDATOR glslangValidator)
        if(OPTICRAFT_GLSLANG_VALIDATOR)
            set(OC_VK_SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets/vulkan_shaders")
            set(OC_VK_SPV_DIR "${CMAKE_CURRENT_BINARY_DIR}/assets/vulkan_shaders")
            find_package(Python3 COMPONENTS Interpreter REQUIRED)
            set(OC_VK_SPVS)
            foreach(shader
                    worldgen_dimension.comp
                    worldgen_village_cells.comp worldgen_village_probe_plan.comp worldgen_village_probe_resolve.comp worldgen_village_layout_atlas.comp worldgen_village_compose_local.comp worldgen_decor_trees.comp worldgen_decor_glowwood.comp worldgen_decor_scene.comp worldgen_decor_columns.comp worldgen_decor_rivers.comp worldgen_decor_cave_stamps.comp worldgen_decor_cave_prepare.comp worldgen_decor_cave_carve.comp worldgen_decor_cave_resolve.comp worldgen_ocean_columns.comp worldgen_flora_columns.comp worldgen_sky_columns.comp worldgen_sky_decor.comp worldgen_sky_apply.comp worldgen_river_smooth_fp32.comp worldgen_cave_prepare.comp worldgen_cave_carve_generated.comp worldgen_region_height.comp worldgen_ridge_height.comp worldgen_ridge_height_exact.comp worldgen_ridge_division_test.comp worldgen_river_graph.comp worldgen_cave_stamps.comp worldgen_climate.comp worldgen_terrain.comp worldgen_layers.comp worldgen_layer_merge.comp worldgen_cave_carve.comp worldgen_cave_resolve.comp worldgen_cave_pack.comp worldgen_cave_batch_carve.comp worldgen_cave_batch_resolve.comp worldgen_cave_batch_pack.comp worldgen_river_height.comp worldgen_river_smooth.comp worldgen_river_resolve.comp worldgen_river_profile.comp worldgen_river_pack.comp worldgen_river_compact_resolve.comp worldgen_river_compact_profile.comp worldgen_river_column_resolve.comp worldgen_river_column_merge.comp worldgen_material_input.comp worldgen_cave_batch_column_pack.comp worldgen_cave_column_merge.comp worldgen_material.comp worldgen_template_overlay.comp worldgen_tree_select.comp worldgen_tree_compact.comp worldgen_village_layout.comp worldgen_village_sites.comp worldgen_village_compact.comp worldgen_village_tile_pack.comp worldgen_village_sites_sample.comp worldgen_village_layout_sample.comp worldgen_village_result_count.comp worldgen_village_result_offsets.comp worldgen_village_result_emit.comp worldgen_village_overlay_filter.comp worldgen_village_overlay_tile_bins.comp worldgen_village_overlay_apply.comp worldgen_village_snapshot_compare.comp worldgen_village_snapshot_audit.comp worldgen_overlay.comp voxel_misc_count.comp voxel_misc_emit.comp voxel_first_mixed.comp
                    voxel_misc.vert voxel_misc.frag
                    voxel_textured.vert voxel_textured.frag
                    minimap_surface.comp voxel_count.comp voxel_emit.comp voxel_finalize.comp
                    voxel_publish.comp voxel_cull.comp voxel_misc_cull.comp voxel_hiz_build.comp voxel_hiz.comp voxel_alpha_sort.comp
                    voxel_debug.vert voxel_debug.frag ui.vert ui.frag vignette.vert vignette.frag post.frag sky.frag item.vert item_far.vert item.frag entity.vert entity.frag)
                set(input "${OC_VK_SHADER_DIR}/${shader}")
                set(output "${OC_VK_SPV_DIR}/${shader}.spv")
                unset(appearance_dep)
                if(shader MATCHES "^voxel_(textured|misc)[.](vert|frag)$")
                    set(appearance_dep "${OC_VK_SHADER_DIR}/chunk_appearance.glsl")
                endif()
                unset(object_light_dep)
                if(shader STREQUAL "entity.frag" OR shader STREQUAL "item.frag")
                    set(object_light_dep "${OC_VK_SHADER_DIR}/object_light.glsl")
                endif()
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
                            "${OC_VK_SHADER_DIR}/local_light_chroma.glsl"
                            ${object_light_dep}
                            "${OC_VK_SHADER_DIR}/voxel_address.glsl"
                            ${appearance_dep}
                        VERBATIM)
                endif()
                list(APPEND OC_VK_SPVS "${output}")
            endforeach()
            # Experimental opaque-plane row mask path. The same shader body
            # is compiled with subgroup ballot enabled; runtime selects this
            # only when the physical device supports compute subgroup ballots.
            foreach(meshShader voxel_count voxel_emit)
                set(meshInput "${OC_VK_SHADER_DIR}/${meshShader}.comp")
                set(meshOutput "${OC_VK_SPV_DIR}/${meshShader}_ballot.comp.spv")
                add_custom_command(OUTPUT "${meshOutput}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${OC_VK_SPV_DIR}"
                    COMMAND ${OPTICRAFT_GLSLANG_VALIDATOR} -V --target-env vulkan1.2
                        "-I${OC_VK_SHADER_DIR}" -DMESH_SUBGROUP_ROW_MASKS=1
                        -o "${meshOutput}" "${meshInput}"
                    DEPENDS "${meshInput}" "${OC_VK_SHADER_DIR}/voxel_row_runs.glsl"
                        "${OC_VK_SHADER_DIR}/mesher_common.glsl"
                        "${OC_VK_SHADER_DIR}/voxel_address.glsl"
                    VERBATIM)
                list(APPEND OC_VK_SPVS "${meshOutput}")
            endforeach()
            add_custom_target(OptiCraft_Vulkan_Shaders DEPENDS ${OC_VK_SPVS})
            add_dependencies(OptiCraft_VulkanBackend OptiCraft_Vulkan_Shaders)

            # Link the Vulkan world/UI backend when the SDK and shader compiler are available.
            target_link_libraries(${PROJECT_NAME} PRIVATE OptiCraft_VulkanBackend)
            target_sources(${PROJECT_NAME} PRIVATE ${SRC_DIR}/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp)
            target_compile_definitions(${PROJECT_NAME} PRIVATE OPTICRAFT_VULKAN_GAME_MIRROR=1 OPTICRAFT_VULKAN_SHADER_DIR=\"${OC_VK_SPV_DIR}\")
            target_compile_definitions(OptiCraft_VulkanBackend PRIVATE OPTICRAFT_VULKAN_SHADER_DIR=\"${OC_VK_SPV_DIR}\")
            add_dependencies(${PROJECT_NAME} OptiCraft_Vulkan_Shaders)
            # Explicit opt-in. Never launch the game as part of a normal build.
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                add_custom_target(orgasm_225
                    COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tools/run_orgasm_225.py"
                            "$<TARGET_FILE:${PROJECT_NAME}>"
                    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
                    DEPENDS ${PROJECT_NAME}
                    USES_TERMINAL VERBATIM)
            endif()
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

include(CTest)
# Regression assertions must not disappear in Release.
function(opticraft_enable_test_assertions target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /UNDEBUG)
    else()
        target_compile_options(${target} PRIVATE -UNDEBUG)
    endif()
endfunction()
if(BUILD_TESTING)
    add_executable(opticraft_local_block_light_cache_test tests/local_block_light_cache.cpp)
    target_include_directories(opticraft_local_block_light_cache_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_local_block_light_cache_test)
    add_test(NAME local_block_light_cache COMMAND opticraft_local_block_light_cache_test)
    add_executable(opticraft_light_dod_test tests/light_dod.cpp)
    target_include_directories(opticraft_light_dod_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_light_dod_test)
    if(OPTICRAFT_NATIVE_ARCH AND NOT MSVC)
        target_compile_options(opticraft_light_dod_test PRIVATE -march=native)
    endif()
    add_test(NAME light_dod COMMAND opticraft_light_dod_test)
    add_executable(opticraft_light_sky_masks_payload_test tests/light_sky_masks_payload.cpp)
    target_include_directories(opticraft_light_sky_masks_payload_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_light_sky_masks_payload_test)
    if(OPTICRAFT_NATIVE_ARCH AND NOT MSVC)
        target_compile_options(opticraft_light_sky_masks_payload_test PRIVATE -march=native)
    endif()
    add_test(NAME light_sky_masks_payload COMMAND opticraft_light_sky_masks_payload_test)
    add_executable(opticraft_light_height_reduction_test tests/light_height_reduction.cpp)
    target_include_directories(opticraft_light_height_reduction_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_light_height_reduction_test)
    if(OPTICRAFT_NATIVE_ARCH AND NOT MSVC)
        target_compile_options(opticraft_light_height_reduction_test PRIVATE -march=native)
    endif()
    add_test(NAME light_height_reduction COMMAND opticraft_light_height_reduction_test)
    add_executable(opticraft_expedition_journal_test tests/expedition_journal.cpp)
    target_include_directories(opticraft_expedition_journal_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_expedition_journal_test)
    add_test(NAME expedition_journal COMMAND opticraft_expedition_journal_test)
    add_executable(opticraft_crypt_expeditions_test tests/crypt_expeditions.cpp src/world/structures/Dungeon_Layout.cpp)
    target_include_directories(opticraft_crypt_expeditions_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_crypt_expeditions_test)
    add_test(NAME crypt_expeditions COMMAND opticraft_crypt_expeditions_test)
    add_executable(opticraft_classic_landmarks_test tests/classic_landmarks.cpp src/world/structures/Temple_Layout.cpp)
    target_include_directories(opticraft_classic_landmarks_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_classic_landmarks_test)
    add_test(NAME classic_landmarks COMMAND opticraft_classic_landmarks_test)
    add_executable(opticraft_heathwatch_layout_test tests/heathwatch_layout.cpp src/world/structures/Temple_Layout.cpp)
    target_include_directories(opticraft_heathwatch_layout_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_heathwatch_layout_test)
    add_test(NAME heathwatch_layout COMMAND opticraft_heathwatch_layout_test)
    add_executable(opticraft_heathwatch_regions_test tests/heathwatch_regions.cpp)
    target_include_directories(opticraft_heathwatch_regions_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_heathwatch_regions_test)
    add_test(NAME heathwatch_regions COMMAND opticraft_heathwatch_regions_test)
    add_executable(opticraft_heathwatch_weaver_test tests/heathwatch_weaver.cpp)
    target_include_directories(opticraft_heathwatch_weaver_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_heathwatch_weaver_test)
    add_test(NAME heathwatch_weaver COMMAND opticraft_heathwatch_weaver_test)
    add_executable(opticraft_heathwatch_weaver_save_test tests/heathwatch_weaver_save.cpp)
    target_include_directories(opticraft_heathwatch_weaver_save_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_heathwatch_weaver_save_test)
    add_test(NAME heathwatch_weaver_save COMMAND opticraft_heathwatch_weaver_save_test)
    add_executable(opticraft_festival_light_test tests/festival_light.cpp)
    target_include_directories(opticraft_festival_light_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_festival_light_test)
    add_test(NAME festival_light COMMAND opticraft_festival_light_test)
    add_executable(opticraft_festival_light_visual_test tests/festival_light_visual.cpp)
    target_include_directories(opticraft_festival_light_visual_test PRIVATE src external/glad/include external/opensimplex)
    opticraft_enable_test_assertions(opticraft_festival_light_visual_test)
    add_test(NAME festival_light_visual COMMAND opticraft_festival_light_visual_test)
    add_executable(opticraft_ocean_survey_test tests/ocean_survey.cpp src/world/structures/Ocean_Layout.cpp)
    target_include_directories(opticraft_ocean_survey_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_ocean_survey_test)
    add_test(NAME ocean_survey COMMAND opticraft_ocean_survey_test)
    add_executable(opticraft_nether_waystation_test tests/nether_waystation.cpp)
    target_include_directories(opticraft_nether_waystation_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_nether_waystation_test)
    add_test(NAME nether_waystation COMMAND opticraft_nether_waystation_test)


    add_executable(opticraft_color_workshop_test tests/color_workshop.cpp)
    target_include_directories(opticraft_color_workshop_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_color_workshop_test)
    add_test(NAME color_workshop COMMAND opticraft_color_workshop_test)
    add_executable(opticraft_color_recipes_test tests/color_recipes.cpp src/world/crafting/Recipe.cpp
        src/world/crafting/Smelting.cpp src/utils/text/Json.cpp src/utils/binary/Binary_Json.cpp)
    target_include_directories(opticraft_color_recipes_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_color_recipes_test)
    add_test(NAME color_recipes COMMAND opticraft_color_recipes_test WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
    add_executable(opticraft_tamped_path_test tests/tamped_path.cpp src/world/blocks/Block_Shapes.cpp)
    target_include_directories(opticraft_tamped_path_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_tamped_path_test)
    add_test(NAME tamped_path COMMAND opticraft_tamped_path_test)

    if(UNIX AND NOT APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_executable(opticraft_knight_axe_contact_test tests/knight_axe_contact.cpp
            src/mobs/Mob.cpp src/mobs/Mob_Model.cpp src/rendering/atlas/Texture.cpp
            src/utils/logging/Logger.cpp external/glad/src/gl.c)
        target_include_directories(opticraft_knight_axe_contact_test PRIVATE
            src external/glad/include external/cgltf external/stb external/opensimplex)
        target_compile_options(opticraft_knight_axe_contact_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_knight_axe_contact_test PRIVATE -Wl,--gc-sections)
        target_link_libraries(opticraft_knight_axe_contact_test PRIVATE OptiAnim::OptiAnim ${CMAKE_DL_LIBS})
        opticraft_enable_test_assertions(opticraft_knight_axe_contact_test)
        add_test(NAME knight_axe_contact COMMAND opticraft_knight_axe_contact_test ${CMAKE_CURRENT_SOURCE_DIR}/assets/mobs/knight.glb)
        add_test(NAME moon_blade_contact COMMAND opticraft_knight_axe_contact_test moon ${CMAKE_CURRENT_SOURCE_DIR}/assets/mobs/moon_princess.glb)
        add_test(NAME sun_hand_contact COMMAND opticraft_knight_axe_contact_test sun ${CMAKE_CURRENT_SOURCE_DIR}/assets/mobs/sun_princess.glb)
        add_test(NAME sun_body_contact COMMAND opticraft_knight_axe_contact_test sun_body ${CMAKE_CURRENT_SOURCE_DIR}/assets/mobs/sun_princess.glb)
        add_test(NAME boss_ground_wave COMMAND opticraft_knight_axe_contact_test wave ${CMAKE_CURRENT_SOURCE_DIR}/assets/mobs/boss_ground_wave.glb)
    endif()
    add_executable(opticraft_knight_visual_fit_test tests/knight_visual_fit.cpp)
    target_include_directories(opticraft_knight_visual_fit_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_knight_visual_fit_test)
    add_test(NAME knight_visual_fit COMMAND opticraft_knight_visual_fit_test)

    add_executable(opticraft_fishing_line_test tests/fishing_line.cpp)
    target_include_directories(opticraft_fishing_line_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_fishing_line_test)
    add_test(NAME fishing_line COMMAND opticraft_fishing_line_test)
    add_executable(opticraft_shield_offhand_test tests/shield_offhand.cpp src/entities/player/Inventory.cpp)
    target_include_directories(opticraft_shield_offhand_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_shield_offhand_test)
    add_test(NAME shield_offhand COMMAND opticraft_shield_offhand_test)
    add_executable(opticraft_chicken_egg_test tests/chicken_egg.cpp)
    target_include_directories(opticraft_chicken_egg_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_chicken_egg_test)
    add_test(NAME chicken_egg COMMAND opticraft_chicken_egg_test)
    add_executable(opticraft_rail_carts_test tests/rail_carts.cpp)
    target_include_directories(opticraft_rail_carts_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_rail_carts_test)
    add_test(NAME rail_carts COMMAND opticraft_rail_carts_test)
    add_executable(opticraft_brew_batch_test tests/brew_batch.cpp src/world/blocks/Block_Entity.cpp
        src/world/blocks/Block_Entity_Store.cpp src/entities/effects/Status_Effects.cpp
        src/utils/text/Json.cpp src/utils/binary/Binary_Json.cpp)
    target_include_directories(opticraft_brew_batch_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_brew_batch_test)
    add_test(NAME brew_batch COMMAND opticraft_brew_batch_test)
    add_executable(opticraft_cauldron_rain_test tests/cauldron_rain.cpp)
    target_include_directories(opticraft_cauldron_rain_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_cauldron_rain_test)
    add_test(NAME cauldron_rain COMMAND opticraft_cauldron_rain_test)
    add_executable(opticraft_crested_whistler_test tests/crested_whistler.cpp)
    target_include_directories(opticraft_crested_whistler_test PRIVATE src external/glad/include external/cgltf external/opensimplex)
    opticraft_enable_test_assertions(opticraft_crested_whistler_test)
    add_test(NAME crested_whistler COMMAND opticraft_crested_whistler_test)
    add_executable(opticraft_sporeback_test tests/sporeback.cpp)
    target_include_directories(opticraft_sporeback_test PRIVATE src external/glad/include external/cgltf external/opensimplex)
    opticraft_enable_test_assertions(opticraft_sporeback_test)
    add_test(NAME sporeback COMMAND opticraft_sporeback_test)
    add_executable(opticraft_skeleton_wake_test tests/skeleton_wake.cpp)
    target_include_directories(opticraft_skeleton_wake_test PRIVATE src external/glad/include external/cgltf external/opensimplex)
    target_link_libraries(opticraft_skeleton_wake_test PRIVATE OptiAnim::OptiAnim)
    opticraft_enable_test_assertions(opticraft_skeleton_wake_test)
    add_test(NAME skeleton_wake COMMAND opticraft_skeleton_wake_test "${CMAKE_CURRENT_SOURCE_DIR}/assets/mobs/skeleton_archer.glb")
    add_executable(opticraft_airfoil_flight_test tests/airfoil_flight.cpp)
    target_include_directories(opticraft_airfoil_flight_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_airfoil_flight_test)
    add_test(NAME airfoil_flight COMMAND opticraft_airfoil_flight_test)

    add_executable(opticraft_rift_advancement_test tests/rift_advancement.cpp)
    target_include_directories(opticraft_rift_advancement_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_rift_advancement_test)
    add_test(NAME rift_advancement COMMAND opticraft_rift_advancement_test)

    add_executable(opticraft_advancement_locales_test tests/advancement_locales.cpp
        src/utils/text/Localization.cpp src/utils/text/Json.cpp
        src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_advancement_locales_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_advancement_locales_test)
    add_test(NAME advancement_locales COMMAND opticraft_advancement_locales_test)
    add_executable(opticraft_slime_landing_test tests/slime_landing.cpp)
    target_include_directories(opticraft_slime_landing_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_slime_landing_test)
    add_test(NAME slime_landing COMMAND opticraft_slime_landing_test)
    add_executable(opticraft_amber_slide_test tests/amber_slide.cpp)
    target_include_directories(opticraft_amber_slide_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_amber_slide_test)
    add_test(NAME amber_slide COMMAND opticraft_amber_slide_test)
    add_executable(opticraft_cobweb_test tests/cobweb.cpp src/world/structures/Mine_Layout.cpp)
    target_include_directories(opticraft_cobweb_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_cobweb_test)
    add_test(NAME cobweb COMMAND opticraft_cobweb_test)
    add_executable(opticraft_survey_map_test tests/survey_map.cpp)
    target_include_directories(opticraft_survey_map_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_survey_map_test)
    add_test(NAME survey_map COMMAND opticraft_survey_map_test)
    add_executable(opticraft_pressure_contact_sampler_test tests/pressure_contact_sampler.cpp)
    target_include_directories(opticraft_pressure_contact_sampler_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_pressure_contact_sampler_test)
    add_test(NAME pressure_contact_sampler COMMAND opticraft_pressure_contact_sampler_test)
    add_test(NAME compiled_assets COMMAND ${CMAKE_COMMAND}
        -DASSET_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/assets
        -DCHECK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/asset_check
        -DJSON2BIN=$<TARGET_FILE:json2bin>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_compiled_assets.cmake)
    add_executable(opticraft_rift_coffer_test tests/rift_coffer.cpp src/entities/player/Inventory.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_rift_coffer_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_rift_coffer_test)
    add_test(NAME rift_coffer COMMAND opticraft_rift_coffer_test)
    add_executable(opticraft_banner_test tests/heraldic_banners.cpp src/world/blocks/Block_Shapes.cpp)
    target_include_directories(opticraft_banner_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_banner_test)
    add_test(NAME heraldic_banners COMMAND opticraft_banner_test)
    add_executable(opticraft_cocoa_pods_test tests/cocoa_pods.cpp src/world/blocks/Block_Shapes.cpp)
    target_include_directories(opticraft_cocoa_pods_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_cocoa_pods_test)
    add_test(NAME cocoa_pods COMMAND opticraft_cocoa_pods_test)
    add_executable(opticraft_rabbit_loot_test tests/rabbit_loot.cpp)
    target_include_directories(opticraft_rabbit_loot_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_rabbit_loot_test)
    add_test(NAME rabbit_loot COMMAND opticraft_rabbit_loot_test)
    add_executable(opticraft_mob_fire_visual_test tests/mob_fire_visual.cpp)
    target_include_directories(opticraft_mob_fire_visual_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_mob_fire_visual_test)
    add_test(NAME mob_fire_visual COMMAND opticraft_mob_fire_visual_test)

    add_executable(opticraft_row_boats_test tests/row_boats.cpp)
    target_include_directories(opticraft_row_boats_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_row_boats_test)
    add_test(NAME row_boats COMMAND opticraft_row_boats_test)
    add_executable(opticraft_armor_stands_test tests/armor_stands.cpp)
    target_include_directories(opticraft_armor_stands_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_armor_stands_test)
    add_test(NAME armor_stands COMMAND opticraft_armor_stands_test)
    add_executable(opticraft_item_frames_test tests/item_frames.cpp)
    target_include_directories(opticraft_item_frames_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_item_frames_test)
    add_test(NAME item_frames COMMAND opticraft_item_frames_test)
    add_executable(opticraft_wall_map_visual_test tests/wall_map_visual.cpp)
    target_include_directories(opticraft_wall_map_visual_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_wall_map_visual_test)
    add_test(NAME wall_map_visual COMMAND opticraft_wall_map_visual_test)

    add_executable(opticraft_sheep_grazing_test tests/sheep_grazing.cpp)
    target_include_directories(opticraft_sheep_grazing_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_sheep_grazing_test)
    add_test(NAME sheep_grazing COMMAND opticraft_sheep_grazing_test)
    add_executable(opticraft_solar_clock_test tests/solar_clock.cpp)
    target_include_directories(opticraft_solar_clock_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_solar_clock_test)
    add_test(NAME solar_clock COMMAND opticraft_solar_clock_test)

    add_executable(opticraft_wayfarer_compass_test tests/wayfarer_compass.cpp)
    target_include_directories(opticraft_wayfarer_compass_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_wayfarer_compass_test)
    add_test(NAME wayfarer_compass COMMAND opticraft_wayfarer_compass_test)
    add_executable(opticraft_rain_visual_test tests/rain_visual.cpp)
    target_include_directories(opticraft_rain_visual_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_rain_visual_test)
    add_test(NAME rain_visual COMMAND opticraft_rain_visual_test)
    add_executable(opticraft_wet_surface_test tests/wet_surface.cpp)
    target_include_directories(opticraft_wet_surface_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_wet_surface_test)
    add_test(NAME wet_surface COMMAND opticraft_wet_surface_test)
    add_executable(opticraft_cave_dust_test tests/cave_dust.cpp)
    target_include_directories(opticraft_cave_dust_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_cave_dust_test)
    add_test(NAME cave_dust COMMAND opticraft_cave_dust_test)
    add_executable(opticraft_cave_drips_test tests/cave_drips.cpp)
    target_include_directories(opticraft_cave_drips_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_cave_drips_test)
    add_test(NAME cave_drips COMMAND opticraft_cave_drips_test)
    add_executable(opticraft_shore_fireflies_test tests/shore_fireflies.cpp)
    target_include_directories(opticraft_shore_fireflies_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_shore_fireflies_test)
    add_test(NAME shore_fireflies COMMAND opticraft_shore_fireflies_test)
    add_executable(opticraft_crown_flecks_test tests/crown_flecks.cpp)
    target_include_directories(opticraft_crown_flecks_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_crown_flecks_test)
    add_test(NAME crown_flecks COMMAND opticraft_crown_flecks_test)








endif()
if(BUILD_TESTING)
    add_executable(opticraft_tick_queue_test tests/tick_queue.cpp src/core/game/Tick.cpp)
    target_include_directories(opticraft_tick_queue_test PRIVATE src)
    target_link_libraries(opticraft_tick_queue_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_tick_queue_test)
    add_test(NAME tick_queue COMMAND opticraft_tick_queue_test)
    add_executable(opticraft_tick_latency_test tests/tick_latency.cpp src/core/game/Tick.cpp)
    target_include_directories(opticraft_tick_latency_test PRIVATE src)
    target_link_libraries(opticraft_tick_latency_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_tick_latency_test)
    add_test(NAME tick_latency COMMAND opticraft_tick_latency_test)
endif()
if(BUILD_TESTING)
    add_executable(opticraft_gpu_region_streaming_order_test tests/gpu_region_streaming_order.cpp)
    target_include_directories(opticraft_gpu_region_streaming_order_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_gpu_region_streaming_order_test)
    add_test(NAME gpu_region_streaming_order COMMAND opticraft_gpu_region_streaming_order_test)
    add_executable(opticraft_resumable_worldgen_budget_test tests/resumable_worldgen_budget.cpp)
    target_include_directories(opticraft_resumable_worldgen_budget_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_resumable_worldgen_budget_test)
    add_test(NAME resumable_worldgen_budget COMMAND opticraft_resumable_worldgen_budget_test)
endif()
if(BUILD_TESTING)
    add_executable(opticraft_chunk_residency_plan_test tests/chunk_residency_plan.cpp)
    target_include_directories(opticraft_chunk_residency_plan_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_chunk_residency_plan_test)
    add_test(NAME chunk_residency_plan COMMAND opticraft_chunk_residency_plan_test)

    add_executable(opticraft_orgasm_gpu_plan_test tests/orgasm_gpu_plan.cpp)
    target_include_directories(opticraft_orgasm_gpu_plan_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_gpu_plan_test)
    add_test(NAME orgasm_gpu_plan COMMAND opticraft_orgasm_gpu_plan_test)

    add_executable(opticraft_orgasm_disk_queue_test tests/orgasm_disk_queue.cpp)
    target_include_directories(opticraft_orgasm_disk_queue_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_disk_queue_test)
    add_test(NAME orgasm_disk_queue COMMAND opticraft_orgasm_disk_queue_test)

    add_executable(opticraft_orgasm_legacy_index_test tests/orgasm_legacy_index.cpp)
    target_include_directories(opticraft_orgasm_legacy_index_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_legacy_index_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_legacy_index_test)
    add_test(NAME orgasm_legacy_index COMMAND opticraft_orgasm_legacy_index_test "${CMAKE_CURRENT_BINARY_DIR}/legacy_index_fixtures")
    add_executable(opticraft_orgasm_contact_deadline_test tests/orgasm_contact_deadline.cpp)
    target_include_directories(opticraft_orgasm_contact_deadline_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_contact_deadline_test)
    add_test(NAME orgasm_contact_deadline COMMAND opticraft_orgasm_contact_deadline_test)
    add_executable(opticraft_river_demand_tiles_test tests/river_demand_tiles.cpp
        src/world/generation/River_Network.cpp external/opensimplex/OpenSimplex2S.c)
    target_include_directories(opticraft_river_demand_tiles_test PRIVATE src external/opensimplex)
    target_link_libraries(opticraft_river_demand_tiles_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_river_demand_tiles_test)
    add_test(NAME river_demand_tiles COMMAND opticraft_river_demand_tiles_test)
    set_tests_properties(river_demand_tiles PROPERTIES ENVIRONMENT "OPTICRAFT_RIVER_DEMAND_TILES=1")
    add_test(NAME river_compact_watershed COMMAND opticraft_river_demand_tiles_test compact)
    set_tests_properties(river_compact_watershed PROPERTIES ENVIRONMENT "OPTICRAFT_RIVER_DEMAND_TILES=1")
    add_test(NAME river_compact_full_raster COMMAND opticraft_river_demand_tiles_test compact)
    set_tests_properties(river_compact_full_raster PROPERTIES ENVIRONMENT "OPTICRAFT_RIVER_DEMAND_TILES=0")
    add_test(NAME river_full_raster_reference COMMAND opticraft_river_demand_tiles_test)
    set_tests_properties(river_full_raster_reference PROPERTIES ENVIRONMENT "OPTICRAFT_RIVER_DEMAND_TILES=0")
    add_executable(opticraft_river_dry_column_test tests/river_dry_column.cpp
        src/world/generation/River_Network.cpp external/opensimplex/OpenSimplex2S.c)
    target_include_directories(opticraft_river_dry_column_test PRIVATE src external/opensimplex)
    target_link_libraries(opticraft_river_dry_column_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_river_dry_column_test)
    add_test(NAME river_dry_column COMMAND opticraft_river_dry_column_test)
    add_test(NAME river_dry_column_reference COMMAND opticraft_river_dry_column_test)
    set_tests_properties(river_dry_column_reference PROPERTIES ENVIRONMENT "OPTICRAFT_RIVER_DIRECT_DRY_COLUMN=0")
    add_executable(opticraft_river_adaptive_points_test tests/river_adaptive_points.cpp
        src/world/generation/River_Network.cpp external/opensimplex/OpenSimplex2S.c)
    target_include_directories(opticraft_river_adaptive_points_test PRIVATE src external/opensimplex)
    target_link_libraries(opticraft_river_adaptive_points_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_river_adaptive_points_test)
    add_test(NAME river_adaptive_points COMMAND opticraft_river_adaptive_points_test)
    add_test(NAME river_adaptive_points_reference COMMAND opticraft_river_adaptive_points_test)
    add_executable(opticraft_far_wall_runs_test tests/far_wall_runs.cpp)
    target_include_directories(opticraft_far_wall_runs_test PRIVATE src)
    target_link_libraries(opticraft_far_wall_runs_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_wall_runs_test)
    add_test(NAME far_wall_runs COMMAND opticraft_far_wall_runs_test)
    add_executable(opticraft_far_compact_y_test tests/far_compact_y.cpp)
    target_include_directories(opticraft_far_compact_y_test PRIVATE src)
    target_link_libraries(opticraft_far_compact_y_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_compact_y_test)
    add_test(NAME far_compact_y COMMAND opticraft_far_compact_y_test)
    add_executable(opticraft_far_material_score_test tests/far_material_score.cpp)
    target_include_directories(opticraft_far_material_score_test PRIVATE src)
    target_link_libraries(opticraft_far_material_score_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_material_score_test)
    add_test(NAME far_material_score COMMAND opticraft_far_material_score_test)
    add_executable(opticraft_far_paged_storage_test tests/far_paged_storage.cpp)
    target_include_directories(opticraft_far_paged_storage_test PRIVATE src)
    target_link_libraries(opticraft_far_paged_storage_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_paged_storage_test)
    add_test(NAME far_paged_storage COMMAND opticraft_far_paged_storage_test)
    add_executable(opticraft_river_lattice_height_rows_test tests/river_lattice_height_rows.cpp)
    target_include_directories(opticraft_river_lattice_height_rows_test PRIVATE src)
    target_link_libraries(opticraft_river_lattice_height_rows_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_river_lattice_height_rows_test)
    add_test(NAME river_lattice_height_rows COMMAND opticraft_river_lattice_height_rows_test)
    add_library(opticraft_river_extra_test_support STATIC src/world/generation/River_Network.cpp external/opensimplex/OpenSimplex2S.c)
    target_include_directories(opticraft_river_extra_test_support PUBLIC src external/opensimplex)
    target_link_libraries(opticraft_river_extra_test_support PUBLIC Threads::Threads)
    opticraft_enable_test_assertions(opticraft_river_extra_test_support)
    add_executable(opticraft_river_normalized_ground_test tests/river_normalized_ground.cpp)
    target_link_libraries(opticraft_river_normalized_ground_test PRIVATE opticraft_river_extra_test_support)
    opticraft_enable_test_assertions(opticraft_river_normalized_ground_test)
    add_test(NAME river_normalized_ground COMMAND opticraft_river_normalized_ground_test)
    add_executable(opticraft_river_scratch_modes_test tests/river_scratch_modes.cpp)
    target_link_libraries(opticraft_river_scratch_modes_test PRIVATE opticraft_river_extra_test_support)
    opticraft_enable_test_assertions(opticraft_river_scratch_modes_test)
    add_test(NAME river_scratch_modes COMMAND opticraft_river_scratch_modes_test)
    add_executable(opticraft_river_forecast_ready_test tests/river_forecast_ready.cpp)
    target_link_libraries(opticraft_river_forecast_ready_test PRIVATE opticraft_river_extra_test_support)
    opticraft_enable_test_assertions(opticraft_river_forecast_ready_test)
    add_test(NAME river_forecast_ready COMMAND opticraft_river_forecast_ready_test)
    add_test(NAME river_demand_tiles_paint_reference COMMAND opticraft_river_demand_tiles_test)
    set_tests_properties(river_demand_tiles_paint_reference PROPERTIES ENVIRONMENT "OPTICRAFT_RIVER_FAST_LATTICE_PAINT=0")

    add_executable(opticraft_far_view_refine_test tests/far_view_refine.cpp)
    target_include_directories(opticraft_far_view_refine_test PRIVATE src)
    target_link_libraries(opticraft_far_view_refine_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_view_refine_test)
    add_test(NAME far_view_refine COMMAND opticraft_far_view_refine_test)
    add_executable(opticraft_far_loading_receipt_test tests/far_loading_receipt.cpp)
    target_include_directories(opticraft_far_loading_receipt_test PRIVATE src)
    target_link_libraries(opticraft_far_loading_receipt_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_loading_receipt_test)
    add_test(NAME far_loading_receipt COMMAND opticraft_far_loading_receipt_test)
    add_executable(opticraft_far_saved_height_cache_test tests/far_saved_height_cache.cpp)
    target_include_directories(opticraft_far_saved_height_cache_test PRIVATE src)
    target_link_libraries(opticraft_far_saved_height_cache_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_saved_height_cache_test)
    add_test(NAME far_saved_height_cache COMMAND opticraft_far_saved_height_cache_test)
    add_executable(opticraft_river_basin_seed_mask_test tests/river_basin_seed_mask.cpp)
    target_include_directories(opticraft_river_basin_seed_mask_test PRIVATE src)
    target_link_libraries(opticraft_river_basin_seed_mask_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_river_basin_seed_mask_test)
    add_test(NAME river_basin_seed_mask COMMAND opticraft_river_basin_seed_mask_test)
    add_executable(opticraft_river_basin_inflow_oracle_test tests/river_basin_inflow_oracle.cpp)
    target_include_directories(opticraft_river_basin_inflow_oracle_test PRIVATE src)
    target_link_libraries(opticraft_river_basin_inflow_oracle_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_river_basin_inflow_oracle_test)
    add_test(NAME river_basin_inflow_oracle COMMAND opticraft_river_basin_inflow_oracle_test)
    add_executable(opticraft_river_normalize_rect_test tests/river_normalize_rect.cpp)
    target_include_directories(opticraft_river_normalize_rect_test PRIVATE src)
    target_link_libraries(opticraft_river_normalize_rect_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_river_normalize_rect_test)
    add_test(NAME river_normalize_rect COMMAND opticraft_river_normalize_rect_test)

    add_executable(opticraft_far_projected_refine_test tests/far_projected_refine.cpp)
    target_include_directories(opticraft_far_projected_refine_test PRIVATE src)
    target_link_libraries(opticraft_far_projected_refine_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_projected_refine_test)
    add_test(NAME far_projected_refine COMMAND opticraft_far_projected_refine_test)

    add_executable(opticraft_far_turn_history_test tests/far_turn_history.cpp)
    target_include_directories(opticraft_far_turn_history_test PRIVATE src)
    target_link_libraries(opticraft_far_turn_history_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_turn_history_test)
    add_test(NAME far_turn_history COMMAND opticraft_far_turn_history_test)

    add_executable(opticraft_far_mesh_recall_test tests/far_mesh_recall.cpp)
    target_include_directories(opticraft_far_mesh_recall_test PRIVATE src)
    target_link_libraries(opticraft_far_mesh_recall_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_mesh_recall_test)
    add_test(NAME far_mesh_recall COMMAND opticraft_far_mesh_recall_test)

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME orgasm_hardware_report
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/orgasm_hardware_report.py")
    endif()
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        if(Python3_Interpreter_FOUND)
            add_test(NAME block_grid_opaque_projection
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/block_grid_opaque_projection.py"
                    --project "${CMAKE_CURRENT_SOURCE_DIR}" --compiler "${CMAKE_CXX_COMPILER}")
        endif()
    endif()

    add_executable(opticraft_river_unvisited_rows_test tests/river_unvisited_rows.cpp)
    target_include_directories(opticraft_river_unvisited_rows_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_river_unvisited_rows_test)
    add_test(NAME river_unvisited_rows COMMAND opticraft_river_unvisited_rows_test)
    add_executable(opticraft_river_small_queue_test tests/river_small_queue.cpp)
    target_include_directories(opticraft_river_small_queue_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_river_small_queue_test)
    add_test(NAME river_small_queue COMMAND opticraft_river_small_queue_test)
    set_tests_properties(river_adaptive_points_reference PROPERTIES ENVIRONMENT "OPTICRAFT_RIVER_ADAPTIVE_POINTS=0")



    add_executable(opticraft_orgasm_host_memory_sampler_test tests/orgasm_host_memory_sampler.cpp)
    target_include_directories(opticraft_orgasm_host_memory_sampler_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_host_memory_sampler_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_host_memory_sampler_test)
    add_test(NAME orgasm_host_memory_sampler COMMAND opticraft_orgasm_host_memory_sampler_test)

    add_executable(opticraft_orgasm_structure_cache_test tests/orgasm_structure_cache.cpp)
    target_include_directories(opticraft_orgasm_structure_cache_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_structure_cache_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_structure_cache_test)
    add_test(NAME orgasm_structure_cache COMMAND opticraft_orgasm_structure_cache_test)

    add_executable(opticraft_orgasm_request_budget_test tests/orgasm_request_budget.cpp)
    target_include_directories(opticraft_orgasm_request_budget_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_request_budget_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_request_budget_test)
    add_test(NAME orgasm_request_budget COMMAND opticraft_orgasm_request_budget_test)
    add_executable(opticraft_orgasm_surface_lane_test tests/orgasm_surface_lane.cpp)
    target_include_directories(opticraft_orgasm_surface_lane_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_surface_lane_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_surface_lane_test)
    add_test(NAME orgasm_surface_lane COMMAND opticraft_orgasm_surface_lane_test)
    add_executable(opticraft_orgasm_retention_test tests/orgasm_retention.cpp)
    target_include_directories(opticraft_orgasm_retention_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_retention_test)
    add_test(NAME orgasm_retention COMMAND opticraft_orgasm_retention_test)
    add_executable(opticraft_orgasm_resident_memory_test tests/orgasm_resident_memory.cpp)
    target_include_directories(opticraft_orgasm_resident_memory_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_resident_memory_test)
    add_test(NAME orgasm_resident_memory COMMAND opticraft_orgasm_resident_memory_test)
    add_executable(opticraft_orgasm_surface_proxy_test tests/orgasm_surface_proxy.cpp)
    target_include_directories(opticraft_orgasm_surface_proxy_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_surface_proxy_test)
    add_test(NAME orgasm_surface_proxy COMMAND opticraft_orgasm_surface_proxy_test)
    add_executable(opticraft_region_cache_ready_value_test tests/region_cache_ready_value.cpp)
    target_include_directories(opticraft_region_cache_ready_value_test PRIVATE src)
    target_link_libraries(opticraft_region_cache_ready_value_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_region_cache_ready_value_test)
    add_test(NAME region_cache_ready_value COMMAND opticraft_region_cache_ready_value_test)
    add_executable(opticraft_orgasm_far_tree_crown_test tests/orgasm_far_tree_crown.cpp)
    target_include_directories(opticraft_orgasm_far_tree_crown_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_tree_crown_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_tree_crown_test)
    add_test(NAME orgasm_far_tree_crown COMMAND opticraft_orgasm_far_tree_crown_test)
    add_executable(opticraft_orgasm_far_relief_detail_test tests/orgasm_far_relief_detail.cpp)
    target_include_directories(opticraft_orgasm_far_relief_detail_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_relief_detail_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_relief_detail_test)
    add_test(NAME orgasm_far_relief_detail COMMAND opticraft_orgasm_far_relief_detail_test)
    add_executable(opticraft_orgasm_far_shore_detail_test tests/orgasm_far_shore_detail.cpp)
    target_include_directories(opticraft_orgasm_far_shore_detail_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_shore_detail_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_shore_detail_test)
    add_test(NAME orgasm_far_shore_detail COMMAND opticraft_orgasm_far_shore_detail_test)
    add_executable(opticraft_orgasm_far_base_reuse_test tests/orgasm_far_base_reuse.cpp)
    target_include_directories(opticraft_orgasm_far_base_reuse_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_base_reuse_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_base_reuse_test)
    add_test(NAME orgasm_far_base_reuse COMMAND opticraft_orgasm_far_base_reuse_test)
    add_executable(opticraft_work_snapshot_hints_test tests/work_snapshot_hints.cpp)
    target_include_directories(opticraft_work_snapshot_hints_test PRIVATE src)
    target_link_libraries(opticraft_work_snapshot_hints_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_work_snapshot_hints_test)
    add_test(NAME work_snapshot_hints COMMAND opticraft_work_snapshot_hints_test)
    add_executable(opticraft_orgasm_far_recenter_carry_test tests/orgasm_far_recenter_carry.cpp)
    target_include_directories(opticraft_orgasm_far_recenter_carry_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_recenter_carry_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_recenter_carry_test)
    add_test(NAME orgasm_far_recenter_carry COMMAND opticraft_orgasm_far_recenter_carry_test)
    add_executable(opticraft_far_mesh_handoff_test tests/far_mesh_handoff.cpp)
    target_include_directories(opticraft_far_mesh_handoff_test PRIVATE src)
    target_link_libraries(opticraft_far_mesh_handoff_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_mesh_handoff_test)
    add_test(NAME far_mesh_handoff COMMAND opticraft_far_mesh_handoff_test)
    add_executable(opticraft_far_sampled_grid_test tests/far_sampled_grid.cpp)
    target_include_directories(opticraft_far_sampled_grid_test PRIVATE src)
    target_link_libraries(opticraft_far_sampled_grid_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_sampled_grid_test)
    add_test(NAME far_sampled_grid COMMAND opticraft_far_sampled_grid_test)
    add_executable(opticraft_far_lookup_plan_test tests/far_lookup_plan.cpp)
    target_include_directories(opticraft_far_lookup_plan_test PRIVATE src)
    target_link_libraries(opticraft_far_lookup_plan_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_lookup_plan_test)
    add_test(NAME far_lookup_plan COMMAND opticraft_far_lookup_plan_test)
    add_executable(opticraft_far_greedy_row_mask_test tests/far_greedy_row_mask.cpp)
    target_include_directories(opticraft_far_greedy_row_mask_test PRIVATE src)
    target_link_libraries(opticraft_far_greedy_row_mask_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_greedy_row_mask_test)
    add_test(NAME far_greedy_row_mask COMMAND opticraft_far_greedy_row_mask_test)
    add_executable(opticraft_orgasm_far_coarse_lead_test tests/orgasm_far_coarse_lead.cpp)
    target_include_directories(opticraft_orgasm_far_coarse_lead_test PRIVATE src external/opensimplex)
    target_link_libraries(opticraft_orgasm_far_coarse_lead_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_coarse_lead_test)
    add_test(NAME orgasm_far_coarse_lead COMMAND opticraft_orgasm_far_coarse_lead_test)
    add_executable(opticraft_far_canonical_quad_test tests/far_canonical_quad.cpp)
    target_include_directories(opticraft_far_canonical_quad_test PRIVATE src external/opensimplex)
    target_link_libraries(opticraft_far_canonical_quad_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_canonical_quad_test)
    add_test(NAME far_canonical_quad COMMAND opticraft_far_canonical_quad_test)
    add_executable(opticraft_far_cell_owner_map_test tests/far_cell_owner_map.cpp)
    target_include_directories(opticraft_far_cell_owner_map_test PRIVATE src external/opensimplex)
    target_link_libraries(opticraft_far_cell_owner_map_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_cell_owner_map_test)
    add_test(NAME far_cell_owner_map COMMAND opticraft_far_cell_owner_map_test)
    add_executable(opticraft_ridge_int_anchor_rows_test tests/ridge_int_anchor_rows.cpp src/world/generation/Ridge_Climate_Row.cpp)
    target_include_directories(opticraft_ridge_int_anchor_rows_test PRIVATE src external/opensimplex)
    target_link_libraries(opticraft_ridge_int_anchor_rows_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_ridge_int_anchor_rows_test)
    add_test(NAME ridge_int_anchor_rows COMMAND opticraft_ridge_int_anchor_rows_test)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(opticraft_ridge_int_anchor_rows_test PRIVATE -ffp-contract=off)
    endif()
    add_executable(opticraft_river_anchor_proof_test tests/river_anchor_proof.cpp src/world/generation/River_Network.cpp external/opensimplex/OpenSimplex2S.c)
    target_include_directories(opticraft_river_anchor_proof_test PRIVATE src external/opensimplex)
    target_link_libraries(opticraft_river_anchor_proof_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_river_anchor_proof_test)
    add_test(NAME river_anchor_proof COMMAND opticraft_river_anchor_proof_test)
    add_executable(opticraft_far_direct_mask_test tests/far_direct_mask.cpp)
    target_include_directories(opticraft_far_direct_mask_test PRIVATE src external/opensimplex)
    target_link_libraries(opticraft_far_direct_mask_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_far_direct_mask_test)
    add_test(NAME far_direct_mask COMMAND opticraft_far_direct_mask_test)
    add_executable(opticraft_orgasm_far_base_tree_reuse_test tests/orgasm_far_base_tree_reuse.cpp)
    target_include_directories(opticraft_orgasm_far_base_tree_reuse_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_base_tree_reuse_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_base_tree_reuse_test)
    add_test(NAME orgasm_far_base_tree_reuse COMMAND opticraft_orgasm_far_base_tree_reuse_test)
    add_executable(opticraft_orgasm_far_sky_base_reuse_test tests/orgasm_far_sky_base_reuse.cpp)
    target_include_directories(opticraft_orgasm_far_sky_base_reuse_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_sky_base_reuse_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_sky_base_reuse_test)
    add_test(NAME orgasm_far_sky_base_reuse COMMAND opticraft_orgasm_far_sky_base_reuse_test)
    add_executable(opticraft_orgasm_far_material_detail_test tests/orgasm_far_material_detail.cpp)
    target_include_directories(opticraft_orgasm_far_material_detail_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_material_detail_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_material_detail_test)
    add_test(NAME orgasm_far_material_detail COMMAND opticraft_orgasm_far_material_detail_test)
    add_executable(opticraft_orgasm_far_water_depth_test tests/orgasm_far_water_depth.cpp)
    target_include_directories(opticraft_orgasm_far_water_depth_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_water_depth_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_water_depth_test)
    add_test(NAME orgasm_far_water_depth COMMAND opticraft_orgasm_far_water_depth_test)
    add_test(NAME orgasm_far_water_depth_legacy COMMAND ${CMAKE_COMMAND} -E env OPTICRAFT_ORGASM_FAR_WATER_DEPTH=0 $<TARGET_FILE:opticraft_orgasm_far_water_depth_test>)
    add_executable(opticraft_orgasm_far_woodland_detail_test tests/orgasm_far_woodland_detail.cpp)
    target_include_directories(opticraft_orgasm_far_woodland_detail_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_woodland_detail_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_woodland_detail_test)
    add_test(NAME orgasm_far_woodland_detail COMMAND opticraft_orgasm_far_woodland_detail_test)
    add_executable(opticraft_orgasm_far_entrance_detail_test tests/orgasm_far_entrance_detail.cpp)
    target_include_directories(opticraft_orgasm_far_entrance_detail_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_entrance_detail_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_entrance_detail_test)
    add_test(NAME orgasm_far_entrance_detail COMMAND opticraft_orgasm_far_entrance_detail_test)
    add_executable(opticraft_orgasm_far_saved_lane_test tests/orgasm_far_saved_lane.cpp)
    target_include_directories(opticraft_orgasm_far_saved_lane_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_saved_lane_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_saved_lane_test)
    add_test(NAME orgasm_far_saved_lane COMMAND opticraft_orgasm_far_saved_lane_test)
    add_executable(opticraft_orgasm_far_empty_mask_test tests/orgasm_far_empty_mask.cpp)
    target_include_directories(opticraft_orgasm_far_empty_mask_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_empty_mask_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_empty_mask_test)
    add_test(NAME orgasm_far_empty_mask COMMAND opticraft_orgasm_far_empty_mask_test)
    add_executable(opticraft_orgasm_far_vertical_below_test tests/orgasm_far_vertical_below.cpp)
    target_include_directories(opticraft_orgasm_far_vertical_below_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_vertical_below_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_vertical_below_test)
    add_test(NAME orgasm_far_vertical_below COMMAND opticraft_orgasm_far_vertical_below_test)
    add_test(NAME orgasm_far_vertical_below_legacy COMMAND ${CMAKE_COMMAND} -E env OPTICRAFT_ORGASM_FAR_VERTICAL_BELOW=0 $<TARGET_FILE:opticraft_orgasm_far_vertical_below_test>)
    add_executable(opticraft_region_packed_rle_test tests/region_packed_rle.cpp)
    target_include_directories(opticraft_region_packed_rle_test PRIVATE src)
    target_link_libraries(opticraft_region_packed_rle_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_region_packed_rle_test)
    add_test(NAME region_packed_rle COMMAND opticraft_region_packed_rle_test)
    add_executable(opticraft_orgasm_cold_light_test tests/orgasm_cold_light.cpp)
    target_include_directories(opticraft_orgasm_cold_light_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_cold_light_test)
    add_test(NAME orgasm_cold_light COMMAND opticraft_orgasm_cold_light_test)
    add_executable(opticraft_orgasm_section_fluid_queue_test tests/orgasm_section_fluid_queue.cpp)
    target_include_directories(opticraft_orgasm_section_fluid_queue_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_section_fluid_queue_test)
    add_test(NAME orgasm_section_fluid_queue COMMAND opticraft_orgasm_section_fluid_queue_test)
    add_executable(opticraft_arrival_liquid_masks_test tests/arrival_liquid_masks.cpp)
    target_include_directories(opticraft_arrival_liquid_masks_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_arrival_liquid_masks_test)
    add_test(NAME arrival_liquid_masks COMMAND opticraft_arrival_liquid_masks_test)
    add_executable(opticraft_arrival_source_masks_test tests/arrival_source_masks.cpp)
    target_include_directories(opticraft_arrival_source_masks_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_arrival_source_masks_test)
    add_test(NAME arrival_source_masks COMMAND opticraft_arrival_source_masks_test)
    add_executable(opticraft_orgasm_exact_visual_test tests/orgasm_exact_visual.cpp src/rendering/vulkan/streaming/GpuWorldCore.cpp)
    target_include_directories(opticraft_orgasm_exact_visual_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_exact_visual_test)
    add_test(NAME orgasm_exact_visual COMMAND opticraft_orgasm_exact_visual_test)
    add_executable(opticraft_orgasm_deferred_interior_test tests/orgasm_deferred_interior.cpp)
    target_include_directories(opticraft_orgasm_deferred_interior_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_deferred_interior_test)
    add_test(NAME orgasm_deferred_interior COMMAND opticraft_orgasm_deferred_interior_test)
    add_executable(opticraft_orgasm_reprioritize_suffix_test tests/orgasm_reprioritize_suffix.cpp)
    target_include_directories(opticraft_orgasm_reprioritize_suffix_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_reprioritize_suffix_test)
    add_test(NAME orgasm_reprioritize_suffix COMMAND opticraft_orgasm_reprioritize_suffix_test)
    add_executable(opticraft_ridge_height_mailbox_test tests/ridge_height_mailbox.cpp)
    target_include_directories(opticraft_ridge_height_mailbox_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_ridge_height_mailbox_test)
    add_test(NAME ridge_height_mailbox COMMAND opticraft_ridge_height_mailbox_test)
    add_executable(opticraft_ridge_height_proof_test tests/ridge_height_proof.cpp)
    target_include_directories(opticraft_ridge_height_proof_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_ridge_height_proof_test)
    add_test(NAME ridge_height_proof COMMAND opticraft_ridge_height_proof_test)
    add_executable(opticraft_ridge_height_forecast_test tests/ridge_height_forecast.cpp)
    target_include_directories(opticraft_ridge_height_forecast_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_ridge_height_forecast_test)
    add_test(NAME ridge_height_forecast COMMAND opticraft_ridge_height_forecast_test)
    add_executable(opticraft_region_cache_probe_test tests/region_cache_probe.cpp)
    target_include_directories(opticraft_region_cache_probe_test PRIVATE src)
    target_link_libraries(opticraft_region_cache_probe_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_region_cache_probe_test)
    add_test(NAME region_cache_probe COMMAND opticraft_region_cache_probe_test)
    add_executable(opticraft_checkpoint_sidecar_capture_test tests/checkpoint_sidecar_capture.cpp)
    target_include_directories(opticraft_checkpoint_sidecar_capture_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_checkpoint_sidecar_capture_test)
    add_test(NAME checkpoint_sidecar_capture COMMAND opticraft_checkpoint_sidecar_capture_test)
    add_executable(opticraft_checkpoint_publication_lane_test tests/checkpoint_publication_lane.cpp)
    target_include_directories(opticraft_checkpoint_publication_lane_test PRIVATE src)
    target_link_libraries(opticraft_checkpoint_publication_lane_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_checkpoint_publication_lane_test)
    add_test(NAME checkpoint_publication_lane COMMAND opticraft_checkpoint_publication_lane_test)
    add_executable(opticraft_deferred_small_file_test tests/deferred_small_file.cpp)
    target_include_directories(opticraft_deferred_small_file_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_deferred_small_file_test)
    add_test(NAME deferred_small_file COMMAND opticraft_deferred_small_file_test)






    add_executable(opticraft_orgasm_region_probe_gate_test tests/orgasm_region_probe_gate.cpp)
    target_include_directories(opticraft_orgasm_region_probe_gate_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_region_probe_gate_test)
    add_test(NAME orgasm_region_probe_gate COMMAND opticraft_orgasm_region_probe_gate_test)
    add_executable(opticraft_orgasm_region_forecast_test tests/orgasm_region_forecast.cpp)
    target_include_directories(opticraft_orgasm_region_forecast_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_orgasm_region_forecast_test)
    add_test(NAME orgasm_region_forecast COMMAND opticraft_orgasm_region_forecast_test)

    add_executable(opticraft_square_chunk_window_test tests/square_chunk_window.cpp)
    target_include_directories(opticraft_square_chunk_window_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_square_chunk_window_test)
    add_test(NAME square_chunk_window COMMAND opticraft_square_chunk_window_test)
endif()
if(BUILD_TESTING)
    add_executable(opticraft_local_light_readiness_test tests/local_light_readiness.cpp)
    target_include_directories(opticraft_local_light_readiness_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_local_light_readiness_test)
    add_test(NAME local_light_readiness COMMAND opticraft_local_light_readiness_test)

    add_executable(opticraft_light_work_state_test tests/light_work_state.cpp)
    target_include_directories(opticraft_light_work_state_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_light_work_state_test)
    add_test(NAME light_work_state COMMAND opticraft_light_work_state_test)

    add_executable(opticraft_first_draw_frustum_test tests/first_draw_frustum.cpp
        src/rendering/vulkan/visibility/GpuFrustum.cpp)
    target_include_directories(opticraft_first_draw_frustum_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_first_draw_frustum_test)
    add_test(NAME first_draw_frustum COMMAND opticraft_first_draw_frustum_test)

    add_executable(opticraft_mesh_transactions_test
        tests/mesh_transactions.cpp
        src/rendering/vulkan/meshing/GpuMeshTransactions.cpp
        src/rendering/vulkan/streaming/GpuWorldCore.cpp)
    target_include_directories(opticraft_mesh_transactions_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_mesh_transactions_test)
    add_test(NAME mesh_transactions COMMAND opticraft_mesh_transactions_test)
    add_executable(opticraft_gpu_mesh_queue_arena_safety_test
        tests/gpu_mesh_queue_arena_safety.cpp
        src/rendering/vulkan/meshing/GpuMeshTransactions.cpp
        src/rendering/vulkan/streaming/GpuWorldCore.cpp)
    target_include_directories(opticraft_gpu_mesh_queue_arena_safety_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_gpu_mesh_queue_arena_safety_test)
    add_test(NAME gpu_mesh_queue_arena_safety COMMAND opticraft_gpu_mesh_queue_arena_safety_test)
    add_executable(opticraft_gpu_mesh_transaction_oom_test
        tests/gpu_mesh_transaction_oom.cpp
        src/rendering/vulkan/meshing/GpuMeshTransactions.cpp
        src/rendering/vulkan/streaming/GpuWorldCore.cpp)
    target_include_directories(opticraft_gpu_mesh_transaction_oom_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_gpu_mesh_transaction_oom_test)
    add_test(NAME gpu_mesh_transaction_oom COMMAND opticraft_gpu_mesh_transaction_oom_test)
endif()
if(BUILD_TESTING AND TARGET OptiCraft_VulkanBackend AND TARGET OptiCraft_Vulkan_Shaders)
    add_executable(opticraft_vulkan_pipeline_cache_header_test tests/vulkan_pipeline_cache_header.cpp)
    target_include_directories(opticraft_vulkan_pipeline_cache_header_test PRIVATE src)
    target_link_libraries(opticraft_vulkan_pipeline_cache_header_test PRIVATE Vulkan::Vulkan)
    opticraft_enable_test_assertions(opticraft_vulkan_pipeline_cache_header_test)
    add_test(NAME vulkan_pipeline_cache_header COMMAND opticraft_vulkan_pipeline_cache_header_test)

    add_executable(opticraft_far_segmented_upload_test tests/far_segmented_upload.cpp)
    target_link_libraries(opticraft_far_segmented_upload_test PRIVATE OptiCraft_VulkanBackend)
    opticraft_enable_test_assertions(opticraft_far_segmented_upload_test)
    add_test(NAME far_segmented_upload COMMAND opticraft_far_segmented_upload_test)
    set_tests_properties(far_segmented_upload PROPERTIES LABELS "hardware;vulkan" TIMEOUT 60)

    add_executable(opticraft_gpu_ridge_division_test tests/gpu_ridge_division.cpp)
    target_link_libraries(opticraft_gpu_ridge_division_test PRIVATE OptiCraft_VulkanBackend)
    add_dependencies(opticraft_gpu_ridge_division_test OptiCraft_Vulkan_Shaders)
    opticraft_enable_test_assertions(opticraft_gpu_ridge_division_test)
    if(NOT MSVC)
        target_compile_options(opticraft_gpu_ridge_division_test PRIVATE -ffp-contract=off)
    endif()
    add_test(NAME gpu_ridge_division COMMAND opticraft_gpu_ridge_division_test "${OC_VK_SPV_DIR}/worldgen_ridge_division_test.comp.spv")
    set_tests_properties(gpu_ridge_division PROPERTIES LABELS "hardware;vulkan" TIMEOUT 240)
    add_executable(opticraft_gpu_ridge_height_test tests/gpu_ridge_height.cpp src/world/generation/Ridge_Climate_Row.cpp)
    target_link_libraries(opticraft_gpu_ridge_height_test PRIVATE OptiCraft_VulkanBackend)
    target_include_directories(opticraft_gpu_ridge_height_test PRIVATE external/opensimplex)
    add_dependencies(opticraft_gpu_ridge_height_test OptiCraft_Vulkan_Shaders)
    opticraft_enable_test_assertions(opticraft_gpu_ridge_height_test)
    if(NOT MSVC)
        target_compile_options(opticraft_gpu_ridge_height_test PRIVATE -ffp-contract=off)
    endif()
    add_test(NAME gpu_ridge_height COMMAND opticraft_gpu_ridge_height_test "${OC_VK_SPV_DIR}/worldgen_ridge_height.comp.spv")
    set_tests_properties(gpu_ridge_height PROPERTIES LABELS "hardware;vulkan" TIMEOUT 240)
    add_test(NAME gpu_ridge_height_exact COMMAND opticraft_gpu_ridge_height_test "${OC_VK_SPV_DIR}/worldgen_ridge_height_exact.comp.spv")
    set_tests_properties(gpu_ridge_height_exact PROPERTIES LABELS "hardware;vulkan" TIMEOUT 240)
    add_test(NAME gpu_ridge_height_strict COMMAND opticraft_gpu_ridge_height_test "${OC_VK_SPV_DIR}/worldgen_ridge_height_exact.comp.spv" strict)
    set_tests_properties(gpu_ridge_height_strict PROPERTIES LABELS "hardware;vulkan" TIMEOUT 240)
    add_executable(opticraft_ridge_spirv_float_contract_test tests/ridge_spirv_float_contract.cpp)
    target_include_directories(opticraft_ridge_spirv_float_contract_test PRIVATE src)
    add_dependencies(opticraft_ridge_spirv_float_contract_test OptiCraft_Vulkan_Shaders)
    opticraft_enable_test_assertions(opticraft_ridge_spirv_float_contract_test)
    add_test(NAME ridge_spirv_float_contract COMMAND opticraft_ridge_spirv_float_contract_test "${OC_VK_SPV_DIR}/worldgen_ridge_height_exact.comp.spv")

    add_executable(opticraft_gpu_mesh_geometry_test tests/gpu_mesh_geometry.cpp)
    target_link_libraries(opticraft_gpu_mesh_geometry_test PRIVATE OptiCraft_VulkanBackend)
    add_dependencies(opticraft_gpu_mesh_geometry_test OptiCraft_Vulkan_Shaders)
    opticraft_enable_test_assertions(opticraft_gpu_mesh_geometry_test)
    add_test(NAME gpu_mesh_geometry COMMAND opticraft_gpu_mesh_geometry_test "${OC_VK_SPV_DIR}")
    set_tests_properties(gpu_mesh_geometry PROPERTIES LABELS "hardware;vulkan" TIMEOUT 240)
endif()
if(BUILD_TESTING)
    add_executable(opticraft_chunk_height_map_test tests/chunk_height_map.cpp)
    target_include_directories(opticraft_chunk_height_map_test PRIVATE src)
    add_test(NAME chunk_height_map COMMAND opticraft_chunk_height_map_test)
endif()
if(BUILD_TESTING)
    add_executable(opticraft_ridge_ore_row_test tests/ridge_ore_row.cpp src/world/generation/Ridge_Ore_Row.cpp)
    target_include_directories(opticraft_ridge_ore_row_test PRIVATE src)
    if(MSVC)
        target_compile_options(opticraft_ridge_ore_row_test PRIVATE /fp:strict)
    else()
        target_compile_options(opticraft_ridge_ore_row_test PRIVATE -ffp-contract=off)
        if(OPTICRAFT_NATIVE_ARCH)
            target_compile_options(opticraft_ridge_ore_row_test PRIVATE -march=native)
        endif()
    endif()
    add_test(NAME ridge_ore_row COMMAND opticraft_ridge_ore_row_test)
    add_executable(opticraft_ridge_climate_rows_test tests/ridge_climate_rows.cpp src/world/generation/Ridge_Climate_Row.cpp)
    target_include_directories(opticraft_ridge_climate_rows_test PRIVATE src external/opensimplex)
    if(OPTICRAFT_NATIVE_ARCH AND NOT MSVC)
        target_compile_options(opticraft_ridge_climate_rows_test PRIVATE -march=native)
    endif()
    add_test(NAME ridge_climate_rows COMMAND opticraft_ridge_climate_rows_test)
    add_executable(opticraft_worldgen_ore_simd_test
        tests/worldgen_ore_simd.cpp external/opensimplex/OpenSimplex2S.c)
    target_include_directories(opticraft_worldgen_ore_simd_test PRIVATE src external/opensimplex)
    if(OPTICRAFT_NATIVE_ARCH AND NOT MSVC)
        target_compile_options(opticraft_worldgen_ore_simd_test PRIVATE -march=native)
    endif()
    opticraft_enable_test_assertions(opticraft_worldgen_ore_simd_test)
    add_test(NAME worldgen_ore_simd COMMAND opticraft_worldgen_ore_simd_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_rift_observatory_test tests/rift_observatory.cpp
        external/opensimplex/OpenSimplex2S.c)
    target_include_directories(opticraft_rift_observatory_test PRIVATE src external/opensimplex)
    opticraft_enable_test_assertions(opticraft_rift_observatory_test)
    add_test(NAME rift_observatory COMMAND opticraft_rift_observatory_test)
endif()
if(BUILD_TESTING AND TARGET OptiCraft_VulkanBackend AND TARGET OptiCraft_Vulkan_Shaders)
    add_executable(opticraft_rift_observatory_vulkan_test tests/rift_observatory.cpp
        external/opensimplex/OpenSimplex2S.c)
    target_include_directories(opticraft_rift_observatory_vulkan_test PRIVATE external/opensimplex)
    target_compile_definitions(opticraft_rift_observatory_vulkan_test PRIVATE RIFT_VULKAN_PARITY)
    target_link_libraries(opticraft_rift_observatory_vulkan_test PRIVATE OptiCraft_VulkanBackend)
    add_dependencies(opticraft_rift_observatory_vulkan_test OptiCraft_Vulkan_Shaders)
    opticraft_enable_test_assertions(opticraft_rift_observatory_vulkan_test)
    add_test(NAME rift_observatory_vulkan COMMAND opticraft_rift_observatory_vulkan_test "${OC_VK_SPV_DIR}")
    set_tests_properties(rift_observatory_vulkan PROPERTIES LABELS "hardware;vulkan" TIMEOUT 120 SKIP_RETURN_CODE 77)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_record_player_test tests/record_player.cpp src/audio/WorldAudio.cpp)
    target_include_directories(opticraft_record_player_test PRIVATE src)
    target_link_libraries(opticraft_record_player_test PRIVATE ${CMAKE_DL_LIBS})
    opticraft_enable_test_assertions(opticraft_record_player_test)
    add_test(NAME record_player COMMAND opticraft_record_player_test)
    add_executable(opticraft_resonator_timbre_test tests/resonator_timbre.cpp src/audio/WorldAudio.cpp)
    target_include_directories(opticraft_resonator_timbre_test PRIVATE src)
    target_link_libraries(opticraft_resonator_timbre_test PRIVATE ${CMAKE_DL_LIBS})
    opticraft_enable_test_assertions(opticraft_resonator_timbre_test)
    add_test(NAME resonator_timbre COMMAND opticraft_resonator_timbre_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_golem_assembly_test tests/golem_assembly.cpp)
    target_include_directories(opticraft_golem_assembly_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_golem_assembly_test)
    add_test(NAME golem_assembly COMMAND opticraft_golem_assembly_test)

    add_executable(opticraft_carved_pumpkin_test tests/carved_pumpkin.cpp)
    target_include_directories(opticraft_carved_pumpkin_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_carved_pumpkin_test)
    add_test(NAME carved_pumpkin COMMAND opticraft_carved_pumpkin_test)

    add_executable(opticraft_gourd_rules_test tests/gourd_rules.cpp)
    target_include_directories(opticraft_gourd_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_gourd_rules_test)
    add_test(NAME gourd_rules COMMAND opticraft_gourd_rules_test)

    add_executable(opticraft_cake_test tests/cake.cpp src/world/blocks/Block_Shapes.cpp)
    target_include_directories(opticraft_cake_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_cake_test)
    add_test(NAME cake COMMAND opticraft_cake_test)

    add_executable(opticraft_liquid_bucket_test tests/liquid_bucket.cpp src/world/blocks/Block_Shapes.cpp)
    target_include_directories(opticraft_liquid_bucket_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_liquid_bucket_test)
    add_test(NAME liquid_bucket COMMAND opticraft_liquid_bucket_test)

    add_executable(opticraft_milk_use_test tests/milk_use.cpp)
    target_include_directories(opticraft_milk_use_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_milk_use_test)
    add_test(NAME milk_use COMMAND opticraft_milk_use_test)

    add_executable(opticraft_golden_food_test tests/golden_food.cpp)
    target_include_directories(opticraft_golden_food_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_golden_food_test)
    add_test(NAME golden_food COMMAND opticraft_golden_food_test)

    add_executable(opticraft_mob_name_tag_test tests/mob_name_tag.cpp)
    target_include_directories(opticraft_mob_name_tag_test PRIVATE src external/glad/include external/cgltf external/opensimplex)
    opticraft_enable_test_assertions(opticraft_mob_name_tag_test)
    add_test(NAME mob_name_tag COMMAND opticraft_mob_name_tag_test)

    add_executable(opticraft_sign_text_test tests/sign_text.cpp)
    target_include_directories(opticraft_sign_text_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_sign_text_test)
    add_test(NAME sign_text COMMAND opticraft_sign_text_test)

    add_executable(opticraft_sponge_test tests/sponge.cpp)
    target_include_directories(opticraft_sponge_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_sponge_test)
    add_test(NAME sponge COMMAND opticraft_sponge_test)

    add_executable(opticraft_chest_visual_test tests/chest_visual.cpp)
    target_include_directories(opticraft_chest_visual_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_chest_visual_test)
    add_test(NAME chest_visual COMMAND opticraft_chest_visual_test)

    add_executable(opticraft_chest_lid_state_test tests/chest_lid_state.cpp)
    target_include_directories(opticraft_chest_lid_state_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_chest_lid_state_test)
    add_test(NAME chest_lid_state COMMAND opticraft_chest_lid_state_test)

    add_executable(opticraft_chest_lid_geometry_test tests/chest_lid_geometry.cpp)
    target_include_directories(opticraft_chest_lid_geometry_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_chest_lid_geometry_test)
    add_test(NAME chest_lid_geometry COMMAND opticraft_chest_lid_geometry_test)

    add_executable(opticraft_spark_repair_test tests/spark_repair.cpp src/entities/player/Inventory.cpp)
    target_include_directories(opticraft_spark_repair_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_spark_repair_test)
    add_test(NAME spark_repair COMMAND opticraft_spark_repair_test)

    add_executable(opticraft_depth_grip_test tests/depth_grip.cpp src/entities/player/Inventory.cpp)
    target_include_directories(opticraft_depth_grip_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_depth_grip_test)
    add_test(NAME depth_grip COMMAND opticraft_depth_grip_test)

    add_executable(opticraft_depth_hum_test tests/depth_hum.cpp)
    target_include_directories(opticraft_depth_hum_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_depth_hum_test)
    add_test(NAME depth_hum COMMAND opticraft_depth_hum_test)
    add_executable(opticraft_reef_pressure_status_test tests/reef_pressure_status.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_reef_pressure_status_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_reef_pressure_status_test)
    add_test(NAME reef_pressure_status COMMAND opticraft_reef_pressure_status_test)

    add_executable(opticraft_ember_arrow_status_test tests/ember_arrow_status.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_ember_arrow_status_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_ember_arrow_status_test)
    add_test(NAME ember_arrow_status COMMAND opticraft_ember_arrow_status_test)

    add_executable(opticraft_armor_ward_rules_test tests/armor_ward_rules.cpp)
    target_include_directories(opticraft_armor_ward_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_armor_ward_rules_test)
    add_test(NAME armor_ward_rules COMMAND opticraft_armor_ward_rules_test)

    add_executable(opticraft_shelf_circle_test tests/shelf_circle.cpp)
    target_include_directories(opticraft_shelf_circle_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_shelf_circle_test)
    add_test(NAME shelf_circle COMMAND opticraft_shelf_circle_test)

    add_executable(opticraft_recipe_knowledge_test tests/recipe_knowledge.cpp)
    target_include_directories(opticraft_recipe_knowledge_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_recipe_knowledge_test)
    add_test(NAME recipe_knowledge COMMAND opticraft_recipe_knowledge_test)

    add_executable(opticraft_bow_force_test tests/bow_force.cpp src/entities/player/Inventory.cpp)
    target_include_directories(opticraft_bow_force_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_bow_force_test)
    add_test(NAME bow_force COMMAND opticraft_bow_force_test)

    add_executable(opticraft_fishing_lucky_float_test tests/fishing_lucky_float.cpp)
    target_include_directories(opticraft_fishing_lucky_float_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_fishing_lucky_float_test)
    add_test(NAME fishing_lucky_float COMMAND opticraft_fishing_lucky_float_test)

    add_executable(opticraft_fishing_water_call_test tests/fishing_water_call.cpp src/entities/player/Inventory.cpp)
    target_include_directories(opticraft_fishing_water_call_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_fishing_water_call_test)
    add_test(NAME fishing_water_call COMMAND opticraft_fishing_water_call_test)

    add_executable(opticraft_stone_borer_break_test tests/stone_borer_break.cpp)
    target_include_directories(opticraft_stone_borer_break_test PRIVATE src external/glad/include)
    opticraft_enable_test_assertions(opticraft_stone_borer_break_test)
    add_test(NAME stone_borer_break COMMAND opticraft_stone_borer_break_test)

    add_executable(opticraft_stone_borer_nests_test tests/stone_borer_nests.cpp src/world/structures/Dungeon_Layout.cpp)
    target_include_directories(opticraft_stone_borer_nests_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_stone_borer_nests_test)
    add_test(NAME stone_borer_nests COMMAND opticraft_stone_borer_nests_test)

    add_executable(opticraft_stone_borer_release_test tests/stone_borer_release.cpp)
    target_include_directories(opticraft_stone_borer_release_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_stone_borer_release_test)
    add_test(NAME stone_borer_release COMMAND opticraft_stone_borer_release_test)

    add_executable(opticraft_rift_equipment_rewards_test tests/rift_equipment_rewards.cpp)
    target_include_directories(opticraft_rift_equipment_rewards_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_rift_equipment_rewards_test)
    add_test(NAME rift_equipment_rewards COMMAND opticraft_rift_equipment_rewards_test)

    add_executable(opticraft_rift_lens_guide_test tests/rift_lens_guide.cpp)
    target_include_directories(opticraft_rift_lens_guide_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_rift_lens_guide_test)
    add_test(NAME rift_lens_guide COMMAND opticraft_rift_lens_guide_test)

    add_executable(opticraft_rift_shrine_layout_test tests/rift_shrine_layout.cpp)
    target_include_directories(opticraft_rift_shrine_layout_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_rift_shrine_layout_test)
    add_test(NAME rift_shrine_layout COMMAND opticraft_rift_shrine_layout_test)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_executable(opticraft_rift_equipment_settings_test tests/rift_equipment_world_settings.cpp
            src/world/storage/World_File.cpp src/core/game/World_Catalog.cpp src/world/dimensions/Dimension.cpp
            src/utils/text/Json.cpp src/utils/text/Localization.cpp src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
        target_include_directories(opticraft_rift_equipment_settings_test PRIVATE src external/glad/include external/opensimplex)
        target_compile_options(opticraft_rift_equipment_settings_test PRIVATE -pthread -ffunction-sections -fdata-sections)
        target_link_options(opticraft_rift_equipment_settings_test PRIVATE -pthread -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_rift_equipment_settings_test)
        add_test(NAME rift_equipment_settings COMMAND opticraft_rift_equipment_settings_test)

        add_executable(opticraft_rift_shrine_world_settings_test tests/rift_shrine_world_settings.cpp
            src/world/storage/World_File.cpp src/core/game/World_Catalog.cpp src/world/dimensions/Dimension.cpp
            src/utils/text/Json.cpp src/utils/text/Localization.cpp src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
        target_include_directories(opticraft_rift_shrine_world_settings_test PRIVATE src external/glad/include external/opensimplex)
        target_compile_options(opticraft_rift_shrine_world_settings_test PRIVATE -pthread -ffunction-sections -fdata-sections)
        target_link_options(opticraft_rift_shrine_world_settings_test PRIVATE -pthread -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_rift_shrine_world_settings_test)
        add_test(NAME rift_shrine_world_settings COMMAND opticraft_rift_shrine_world_settings_test)

        add_executable(opticraft_snow_refuge_world_settings_test tests/snow_refuge_world_settings.cpp
            src/world/storage/World_File.cpp src/core/game/World_Catalog.cpp src/world/dimensions/Dimension.cpp
            src/utils/text/Json.cpp src/utils/text/Localization.cpp src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
        target_include_directories(opticraft_snow_refuge_world_settings_test PRIVATE src external/glad/include external/opensimplex)
        target_compile_options(opticraft_snow_refuge_world_settings_test PRIVATE -pthread -ffunction-sections -fdata-sections)
        target_link_options(opticraft_snow_refuge_world_settings_test PRIVATE -pthread -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_snow_refuge_world_settings_test)
        add_test(NAME snow_refuge_world_settings COMMAND opticraft_snow_refuge_world_settings_test)

        add_executable(opticraft_desert_cistern_world_settings_test tests/desert_cistern_world_settings.cpp
            src/world/storage/World_File.cpp src/core/game/World_Catalog.cpp src/world/dimensions/Dimension.cpp
            src/utils/text/Json.cpp src/utils/text/Localization.cpp src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
        target_include_directories(opticraft_desert_cistern_world_settings_test PRIVATE src external/glad/include external/opensimplex)
        target_compile_options(opticraft_desert_cistern_world_settings_test PRIVATE -pthread -ffunction-sections -fdata-sections)
        target_link_options(opticraft_desert_cistern_world_settings_test PRIVATE -pthread -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_desert_cistern_world_settings_test)
        add_test(NAME desert_cistern_world_settings COMMAND opticraft_desert_cistern_world_settings_test)
    endif()

    # Production codecs pull in engine TUs; Linux GCC/Clang can discard their
    # unused rendering/physics sections in this small stand-alone fixture.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_executable(opticraft_fishing_water_call_codec_test tests/fishing_water_call_codec.cpp
            src/entities/player/Inventory.cpp src/entities/items/Dropped_Item.cpp
            src/world/blocks/Block_Entity_Store.cpp src/world/blocks/Block_Entity.cpp
            src/utils/text/Json.cpp src/utils/logging/Logger.cpp src/utils/binary/Binary_Json.cpp
            src/world/crafting/Crop_Manager.cpp src/entities/effects/Status_Effects.cpp)
        target_include_directories(opticraft_fishing_water_call_codec_test PRIVATE src
            external/glad/include external/opensimplex)
        target_compile_options(opticraft_fishing_water_call_codec_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_fishing_water_call_codec_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_fishing_water_call_codec_test)
        add_test(NAME fishing_water_call_codec COMMAND opticraft_fishing_water_call_codec_test)

        add_executable(opticraft_wide_swing_codec_test tests/wide_swing_codec.cpp
            src/entities/player/Inventory.cpp src/entities/items/Dropped_Item.cpp
            src/world/blocks/Block_Entity_Store.cpp src/world/blocks/Block_Entity.cpp
            src/utils/text/Json.cpp src/utils/logging/Logger.cpp src/utils/binary/Binary_Json.cpp
            src/world/crafting/Crop_Manager.cpp src/entities/effects/Status_Effects.cpp)
        target_include_directories(opticraft_wide_swing_codec_test PRIVATE src
            external/glad/include external/opensimplex)
        target_compile_options(opticraft_wide_swing_codec_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_wide_swing_codec_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_wide_swing_codec_test)
        add_test(NAME wide_swing_codec COMMAND opticraft_wide_swing_codec_test)

        add_executable(opticraft_enchant_rank_codec_test tests/enchant_rank_codec.cpp
            src/entities/player/Inventory.cpp src/entities/items/Dropped_Item.cpp
            src/world/blocks/Block_Entity_Store.cpp src/world/blocks/Block_Entity.cpp
            src/utils/text/Json.cpp src/utils/logging/Logger.cpp src/utils/binary/Binary_Json.cpp
            src/world/crafting/Crop_Manager.cpp src/entities/effects/Status_Effects.cpp)
        target_include_directories(opticraft_enchant_rank_codec_test PRIVATE src
            external/glad/include external/opensimplex)
        target_compile_options(opticraft_enchant_rank_codec_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_enchant_rank_codec_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_enchant_rank_codec_test)
        add_test(NAME enchant_rank_codec COMMAND opticraft_enchant_rank_codec_test)

        add_executable(opticraft_second_flight_catalog_test tests/integration/second_flight_catalog.cpp
            src/entities/player/Inventory.cpp src/entities/effects/Status_Effects.cpp
            src/world/blocks/Block_Entity_Store.cpp src/world/blocks/Block_Entity.cpp
            src/utils/text/Json.cpp src/utils/logging/Logger.cpp src/utils/binary/Binary_Json.cpp
            src/world/crafting/Crop_Manager.cpp)
        target_compile_definitions(opticraft_second_flight_catalog_test PRIVATE OC_SECOND_FLIGHT_STUB_BLOCKS)
        target_include_directories(opticraft_second_flight_catalog_test PRIVATE src
            external/glad/include external/opensimplex)
        target_compile_options(opticraft_second_flight_catalog_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_second_flight_catalog_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_second_flight_catalog_test)
        add_test(NAME second_flight_catalog COMMAND opticraft_second_flight_catalog_test)

        add_executable(opticraft_tide_tread_catalog_test tests/integration/tide_tread_catalog.cpp
            src/entities/player/Inventory.cpp src/entities/effects/Status_Effects.cpp
            src/world/blocks/Block_Entity_Store.cpp src/world/blocks/Block_Entity.cpp
            src/utils/text/Json.cpp src/utils/logging/Logger.cpp src/utils/binary/Binary_Json.cpp
            src/world/crafting/Crop_Manager.cpp)
        target_compile_definitions(opticraft_tide_tread_catalog_test PRIVATE OC_TIDE_TREAD_STUB_BLOCKS)
        target_include_directories(opticraft_tide_tread_catalog_test PRIVATE src
            external/glad/include external/opensimplex)
        target_compile_options(opticraft_tide_tread_catalog_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_tide_tread_catalog_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_tide_tread_catalog_test)
        add_test(NAME tide_tread_catalog COMMAND opticraft_tide_tread_catalog_test)

        add_executable(opticraft_ember_trail_catalog_test tests/integration/ember_trail_catalog.cpp
            src/entities/player/Inventory.cpp src/entities/effects/Status_Effects.cpp
            src/world/blocks/Block_Entity_Store.cpp src/world/blocks/Block_Entity.cpp
            src/utils/text/Json.cpp src/utils/logging/Logger.cpp src/utils/binary/Binary_Json.cpp
            src/world/crafting/Crop_Manager.cpp)
        target_compile_definitions(opticraft_ember_trail_catalog_test PRIVATE OC_EMBER_TRAIL_STUB_BLOCKS)
        target_include_directories(opticraft_ember_trail_catalog_test PRIVATE src
            external/glad/include external/opensimplex)
        target_compile_options(opticraft_ember_trail_catalog_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_ember_trail_catalog_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_ember_trail_catalog_test)
        add_test(NAME ember_trail_catalog COMMAND opticraft_ember_trail_catalog_test)

        add_executable(opticraft_specialist_ward_catalog_test tests/integration/specialist_ward_catalog.cpp
            src/entities/player/Inventory.cpp src/entities/effects/Status_Effects.cpp
            src/world/blocks/Block_Entity_Store.cpp src/world/blocks/Block_Entity.cpp
            src/utils/text/Json.cpp src/utils/logging/Logger.cpp src/utils/binary/Binary_Json.cpp
            src/world/crafting/Crop_Manager.cpp)
        target_compile_definitions(opticraft_specialist_ward_catalog_test PRIVATE OC_SPECIALIST_WARD_STUB_BLOCKS)
        target_include_directories(opticraft_specialist_ward_catalog_test PRIVATE src
            external/glad/include external/opensimplex)
        target_compile_options(opticraft_specialist_ward_catalog_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_specialist_ward_catalog_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_specialist_ward_catalog_test)
        add_test(NAME specialist_ward_catalog COMMAND opticraft_specialist_ward_catalog_test)

        add_executable(opticraft_anvil_transaction_test tests/anvil_transaction.cpp
            src/entities/player/Inventory.cpp src/entities/effects/Status_Effects.cpp)
        target_include_directories(opticraft_anvil_transaction_test PRIVATE src)
        target_compile_options(opticraft_anvil_transaction_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_anvil_transaction_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_anvil_transaction_test)
        add_test(NAME anvil_transaction COMMAND opticraft_anvil_transaction_test)

        add_executable(opticraft_named_stack_readers_test tests/named_stack_readers.cpp
            src/entities/player/Inventory.cpp
            src/world/blocks/Block_Entity_Store.cpp src/world/blocks/Block_Entity.cpp
            src/utils/text/Json.cpp src/utils/logging/Logger.cpp src/utils/binary/Binary_Json.cpp
            src/world/crafting/Crop_Manager.cpp src/entities/effects/Status_Effects.cpp)
        target_include_directories(opticraft_named_stack_readers_test PRIVATE src
            external/glad/include external/opensimplex)
        target_compile_options(opticraft_named_stack_readers_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_named_stack_readers_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_named_stack_readers_test)
        add_test(NAME named_stack_readers COMMAND opticraft_named_stack_readers_test)

        add_executable(opticraft_shelf_purchase_test tests/shelf_purchase.cpp
            src/entities/player/Inventory.cpp src/entities/effects/Status_Effects.cpp)
        target_include_directories(opticraft_shelf_purchase_test PRIVATE src)
        target_compile_options(opticraft_shelf_purchase_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_shelf_purchase_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_shelf_purchase_test)
        add_test(NAME shelf_purchase COMMAND opticraft_shelf_purchase_test)

        add_executable(opticraft_anvil_work_codec_test tests/anvil_work_persistence.cpp
            src/entities/player/Inventory.cpp src/entities/items/Dropped_Item.cpp
            src/world/blocks/Block_Entity_Store.cpp src/world/blocks/Block_Entity.cpp
            src/utils/text/Json.cpp src/utils/logging/Logger.cpp src/utils/binary/Binary_Json.cpp
            src/world/crafting/Crop_Manager.cpp src/entities/effects/Status_Effects.cpp)
        target_include_directories(opticraft_anvil_work_codec_test PRIVATE src
            external/glad/include external/opensimplex)
        target_compile_options(opticraft_anvil_work_codec_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_anvil_work_codec_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_anvil_work_codec_test)
        add_test(NAME anvil_work_codec COMMAND opticraft_anvil_work_codec_test)

        add_executable(opticraft_enchant_text_codec_test tests/enchant_text_codec.cpp
            src/entities/player/Inventory.cpp src/entities/items/Dropped_Item.cpp
            src/world/blocks/Block_Entity.cpp
            src/utils/text/Json.cpp src/utils/logging/Logger.cpp src/utils/binary/Binary_Json.cpp
            src/world/crafting/Crop_Manager.cpp src/entities/effects/Status_Effects.cpp)
        target_include_directories(opticraft_enchant_text_codec_test PRIVATE src
            external/glad/include external/opensimplex)
        target_compile_options(opticraft_enchant_text_codec_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_enchant_text_codec_test PRIVATE -Wl,--gc-sections)
        opticraft_enable_test_assertions(opticraft_enchant_text_codec_test)
        add_test(NAME enchant_text_codec COMMAND opticraft_enchant_text_codec_test)
    endif()

    add_executable(opticraft_snow_guardian_trail_test tests/snow_guardian_trail.cpp)
    target_include_directories(opticraft_snow_guardian_trail_test PRIVATE src external/opensimplex)
    opticraft_enable_test_assertions(opticraft_snow_guardian_trail_test)
    add_test(NAME snow_guardian_trail COMMAND opticraft_snow_guardian_trail_test)
    add_executable(opticraft_snow_guardian_mask_test tests/snow_guardian_mask.cpp)
    target_include_directories(opticraft_snow_guardian_mask_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_snow_guardian_mask_test)
    add_test(NAME snow_guardian_mask COMMAND opticraft_snow_guardian_mask_test)
    add_executable(opticraft_snow_guardian_climate_test tests/snow_guardian_climate.cpp)
    target_include_directories(opticraft_snow_guardian_climate_test PRIVATE src external/opensimplex)
    opticraft_enable_test_assertions(opticraft_snow_guardian_climate_test)
    add_test(NAME snow_guardian_climate COMMAND opticraft_snow_guardian_climate_test)
    if(Python3_Interpreter_FOUND)
        add_test(NAME snow_guardian_mask_model
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/snow_guardian_mask_model.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/mobs/snow_guardian.glb"
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/mobs/snow_guardian_unmasked.glb")
    endif()


    add_executable(opticraft_anchor_vault_save_test tests/anchor_vault_save.cpp)
    target_include_directories(opticraft_anchor_vault_save_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_anchor_vault_save_test)
    add_test(NAME anchor_vault_save COMMAND opticraft_anchor_vault_save_test)

    add_executable(opticraft_villager_curse_test tests/villager_curse.cpp)
    target_include_directories(opticraft_villager_curse_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_villager_curse_test)
    add_test(NAME villager_curse COMMAND opticraft_villager_curse_test)

    add_executable(opticraft_knight_seal_codec_test tests/knight_seal_codec.cpp)
    target_include_directories(opticraft_knight_seal_codec_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_knight_seal_codec_test)
    add_test(NAME knight_seal_codec COMMAND opticraft_knight_seal_codec_test)

    add_executable(opticraft_pig_saddle_save_test tests/pig_saddle_save.cpp)
    target_include_directories(opticraft_pig_saddle_save_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_pig_saddle_save_test)
    add_test(NAME pig_saddle_save COMMAND opticraft_pig_saddle_save_test)

    add_executable(opticraft_pig_ride_rules_test tests/pig_ride_rules.cpp)
    target_include_directories(opticraft_pig_ride_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_pig_ride_rules_test)
    add_test(NAME pig_ride_rules COMMAND opticraft_pig_ride_rules_test)
    add_executable(opticraft_pig_boost_test tests/pig_boost.cpp src/entities/player/Inventory.cpp)
    target_include_directories(opticraft_pig_boost_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_pig_boost_test)
    add_test(NAME pig_boost COMMAND opticraft_pig_boost_test)

    add_executable(opticraft_pack_caravan_test tests/pack_caravan.cpp)
    target_include_directories(opticraft_pack_caravan_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_pack_caravan_test)
    add_test(NAME pack_caravan COMMAND opticraft_pack_caravan_test)

    add_executable(opticraft_weakness_potion_test tests/weakness_potion.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_weakness_potion_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_weakness_potion_test)
    add_test(NAME weakness_potion COMMAND opticraft_weakness_potion_test)
    add_executable(opticraft_weakness_forms_test tests/integration/weakness_matrix.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_weakness_forms_test PRIVATE src)
    target_compile_definitions(opticraft_weakness_forms_test PRIVATE WEAKNESS_STAGE126_STUB_REGISTRY)
    opticraft_enable_test_assertions(opticraft_weakness_forms_test)
    add_test(NAME weakness_forms COMMAND opticraft_weakness_forms_test)
    add_executable(opticraft_instant_potions_test tests/integration/instant_potion_matrix.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_instant_potions_test PRIVATE src)
    target_compile_definitions(opticraft_instant_potions_test PRIVATE OC_MATRIX_STUB_BLOCKS OC_STAGE127_INSTANT_CLOUD)
    opticraft_enable_test_assertions(opticraft_instant_potions_test)
    add_test(NAME instant_potions COMMAND opticraft_instant_potions_test)
    add_executable(opticraft_potion_corruption_test tests/integration/corruption_matrix.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_potion_corruption_test PRIVATE src)
    target_compile_definitions(opticraft_potion_corruption_test PRIVATE OC_CORRUPTION_STUB_BLOCKS)
    opticraft_enable_test_assertions(opticraft_potion_corruption_test)
    add_test(NAME potion_corruption COMMAND opticraft_potion_corruption_test)
    add_executable(opticraft_might_brews_test tests/might_brews.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_might_brews_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_might_brews_test)
    add_test(NAME might_brews COMMAND opticraft_might_brews_test)
    add_executable(opticraft_strength_damage_test tests/strength_damage.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_strength_damage_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_strength_damage_test)
    add_test(NAME strength_damage COMMAND opticraft_strength_damage_test)

    add_executable(opticraft_anvil_wear_rules_test tests/anvil_wear_rules.cpp)
    target_include_directories(opticraft_anvil_wear_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_anvil_wear_rules_test)
    add_test(NAME anvil_wear_rules COMMAND opticraft_anvil_wear_rules_test)

    add_executable(opticraft_enchant_catalog_test tests/enchant_catalog.cpp)
    target_include_directories(opticraft_enchant_catalog_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_enchant_catalog_test)
    add_test(NAME enchant_catalog COMMAND opticraft_enchant_catalog_test)

    add_executable(opticraft_mine_spinner_rules_test tests/mine_spinner_rules.cpp)
    target_include_directories(opticraft_mine_spinner_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_mine_spinner_rules_test)
    add_test(NAME mine_spinner_rules COMMAND opticraft_mine_spinner_rules_test)

    add_executable(opticraft_rime_archer_rules_test tests/rime_archer_rules.cpp)
    target_include_directories(opticraft_rime_archer_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_rime_archer_rules_test)
    add_test(NAME rime_archer_rules COMMAND opticraft_rime_archer_rules_test)

    add_executable(opticraft_dune_worn_rules_test tests/dune_worn_rules.cpp)
    target_include_directories(opticraft_dune_worn_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_dune_worn_rules_test)
    add_test(NAME dune_worn_rules COMMAND opticraft_dune_worn_rules_test)

    add_executable(opticraft_dry_cistern_layout_test tests/dry_cistern_layout.cpp src/world/structures/Temple_Layout.cpp)
    target_include_directories(opticraft_dry_cistern_layout_test PRIVATE src external/opensimplex)
    opticraft_enable_test_assertions(opticraft_dry_cistern_layout_test)
    add_test(NAME dry_cistern_layout COMMAND opticraft_dry_cistern_layout_test)

    add_executable(opticraft_snow_refuge_layout_test tests/snow_refuge_layout.cpp src/world/structures/Temple_Layout.cpp)
    target_include_directories(opticraft_snow_refuge_layout_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_snow_refuge_layout_test)
    add_test(NAME snow_refuge_layout COMMAND opticraft_snow_refuge_layout_test)

    add_executable(opticraft_snow_refuge_residents_test tests/snow_refuge_residents.cpp)
    target_include_directories(opticraft_snow_refuge_residents_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_snow_refuge_residents_test)
    add_test(NAME snow_refuge_residents COMMAND opticraft_snow_refuge_residents_test)

    add_executable(opticraft_sword_sweep_rules_test tests/sword_sweep_rules.cpp)
    target_include_directories(opticraft_sword_sweep_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_sword_sweep_rules_test)
    add_test(NAME sword_sweep_rules COMMAND opticraft_sword_sweep_rules_test)
    add_executable(opticraft_player_frame_status_test tests/player_frame_status.cpp)
    target_include_directories(opticraft_player_frame_status_test PRIVATE src external/glad/include external/opensimplex)
    target_link_libraries(opticraft_player_frame_status_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_player_frame_status_test)
    add_test(NAME player_frame_status COMMAND opticraft_player_frame_status_test)

    add_executable(opticraft_pack_donkey_save_test tests/pack_donkey_save.cpp)
    target_include_directories(opticraft_pack_donkey_save_test PRIVATE src external/glad/include external/opensimplex)
    opticraft_enable_test_assertions(opticraft_pack_donkey_save_test)
    add_test(NAME pack_donkey_save COMMAND opticraft_pack_donkey_save_test)

    add_executable(opticraft_mule_breeding_test tests/mule_breeding.cpp tests/pack_donkey_save.cpp)
    target_compile_definitions(opticraft_mule_breeding_test PRIVATE OPTICRAFT_PACK_SAVE_REGISTRY_ONLY=1)
    target_include_directories(opticraft_mule_breeding_test PRIVATE src external/glad/include external/opensimplex)
    opticraft_enable_test_assertions(opticraft_mule_breeding_test)
    add_test(NAME mule_breeding COMMAND opticraft_mule_breeding_test)

    add_executable(opticraft_horse_barding_save_test tests/horse_barding_save.cpp tests/pack_donkey_save.cpp)
    target_compile_definitions(opticraft_horse_barding_save_test PRIVATE OPTICRAFT_PACK_SAVE_REGISTRY_ONLY=1)
    target_include_directories(opticraft_horse_barding_save_test PRIVATE src external/glad/include external/opensimplex)
    opticraft_enable_test_assertions(opticraft_horse_barding_save_test)
    add_test(NAME horse_barding_save COMMAND opticraft_horse_barding_save_test)

    add_executable(opticraft_horse_barding_loot_test tests/horse_barding_loot.cpp)
    target_include_directories(opticraft_horse_barding_loot_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_horse_barding_loot_test)
    add_test(NAME horse_barding_loot COMMAND opticraft_horse_barding_loot_test)

    add_executable(opticraft_torch_mount_test tests/torch_mount.cpp src/world/blocks/Block_Shapes.cpp)
    target_include_directories(opticraft_torch_mount_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_torch_mount_test)
    add_test(NAME torch_mount COMMAND opticraft_torch_mount_test)

    add_executable(opticraft_copper_books_test tests/copper_books.cpp src/world/blocks/Block_Entity.cpp
        src/world/blocks/Block_Entity_Store.cpp src/entities/effects/Status_Effects.cpp
        src/utils/text/Json.cpp src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_copper_books_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_copper_books_test)
    add_test(NAME copper_books COMMAND opticraft_copper_books_test)

    add_executable(opticraft_copper_wire_shape_test tests/copper_wire_shape.cpp src/world/blocks/Block_Shapes.cpp)
    target_include_directories(opticraft_copper_wire_shape_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_copper_wire_shape_test)
    add_test(NAME copper_wire_shape COMMAND opticraft_copper_wire_shape_test)

    add_executable(opticraft_expedition_beacon_test tests/expedition_beacon.cpp)
    target_include_directories(opticraft_expedition_beacon_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_expedition_beacon_test)
    add_test(NAME expedition_beacon COMMAND opticraft_expedition_beacon_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_celestial_death_test tests/celestial_death.cpp)
    target_include_directories(opticraft_celestial_death_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_celestial_death_test)
    add_test(NAME celestial_death COMMAND opticraft_celestial_death_test)
    add_executable(opticraft_solar_afterimage_test tests/solar_afterimage.cpp)
    target_include_directories(opticraft_solar_afterimage_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_solar_afterimage_test)
    add_test(NAME solar_afterimage COMMAND opticraft_solar_afterimage_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_game_chat_test tests/game_chat.cpp src/core/game/Game_Chat.cpp)
    target_include_directories(opticraft_game_chat_test PRIVATE src external/glad/include)
    opticraft_enable_test_assertions(opticraft_game_chat_test)
    add_test(NAME game_chat COMMAND opticraft_game_chat_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_game_owner_clocks_test tests/game_owner_clocks.cpp)
    target_include_directories(opticraft_game_owner_clocks_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_game_owner_clocks_test)
    add_test(NAME game_owner_clocks COMMAND opticraft_game_owner_clocks_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_portal_transit_test tests/portal_transit.cpp src/world/portals/Portal_Transit.cpp)
    target_include_directories(opticraft_portal_transit_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_portal_transit_test)
    add_test(NAME portal_transit COMMAND opticraft_portal_transit_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_addressed_caves_test tests/addressed_caves.cpp)
    target_include_directories(opticraft_addressed_caves_test PRIVATE src)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(opticraft_addressed_caves_test PRIVATE -ffp-contract=off -fno-fast-math)
    endif()
    opticraft_enable_test_assertions(opticraft_addressed_caves_test)
    add_test(NAME addressed_caves COMMAND opticraft_addressed_caves_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_cave_point_raster_test tests/cave_point_raster.cpp
        src/world/generation/Cave_Network.cpp external/opensimplex/OpenSimplex2S.c)
    target_include_directories(opticraft_cave_point_raster_test PRIVATE src external/opensimplex)
    opticraft_enable_test_assertions(opticraft_cave_point_raster_test)
    add_test(NAME cave_point_raster COMMAND opticraft_cave_point_raster_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_cold_family_rules_test tests/cold_family_rules.cpp)
    target_include_directories(opticraft_cold_family_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_cold_family_rules_test)
    add_test(NAME cold_family_rules COMMAND opticraft_cold_family_rules_test)

    add_executable(opticraft_cold_family_save_test tests/cold_family_save.cpp)
    target_include_directories(opticraft_cold_family_save_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_cold_family_save_test)
    add_test(NAME cold_family_save COMMAND opticraft_cold_family_save_test ${CMAKE_CURRENT_BINARY_DIR}/cold_family_save_world)
endif()

if(BUILD_TESTING AND UNIX AND NOT APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_executable(opticraft_snow_aurochs_model_test tests/integration/snow_aurochs_model.cpp
        src/mobs/Mob_Model.cpp src/rendering/atlas/Texture.cpp src/utils/logging/Logger.cpp external/glad/src/gl.c)
    target_include_directories(opticraft_snow_aurochs_model_test PRIVATE
        src external/glad/include external/cgltf external/stb)
    target_compile_options(opticraft_snow_aurochs_model_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(opticraft_snow_aurochs_model_test PRIVATE -Wl,--gc-sections)
    target_link_libraries(opticraft_snow_aurochs_model_test PRIVATE OptiAnim::OptiAnim ${CMAKE_DL_LIBS})
    add_test(NAME snow_aurochs_adult_model COMMAND opticraft_snow_aurochs_model_test ${CMAKE_CURRENT_SOURCE_DIR}/assets/mobs/snow_aurochs.glb)
    add_test(NAME snow_aurochs_calf_model COMMAND opticraft_snow_aurochs_model_test ${CMAKE_CURRENT_SOURCE_DIR}/assets/mobs/snow_aurochs_calf.glb)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_thunderstorm_test tests/thunderstorm.cpp src/core/game/Weather_Cycle.cpp)
    target_include_directories(opticraft_thunderstorm_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_thunderstorm_test)
    add_test(NAME thunderstorm COMMAND opticraft_thunderstorm_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_web_rider_rules_test tests/web_rider_rules.cpp)
    target_include_directories(opticraft_web_rider_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_web_rider_rules_test)
    add_test(NAME web_rider_rules COMMAND opticraft_web_rider_rules_test)

    add_executable(opticraft_compound_wild_save_test tests/compound_wild_save.cpp)
    target_include_directories(opticraft_compound_wild_save_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_compound_wild_save_test)
    add_test(NAME compound_wild_save COMMAND opticraft_compound_wild_save_test)

    if(UNIX AND NOT APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_executable(opticraft_skeleton_spider_riding_pose_test tests/integration/skeleton_spider_riding_pose.cpp
            src/mobs/Mob.cpp src/mobs/Mob_Model.cpp src/rendering/atlas/Texture.cpp
            src/utils/logging/Logger.cpp external/glad/src/gl.c)
        target_include_directories(opticraft_skeleton_spider_riding_pose_test PRIVATE
            src external/glad/include external/cgltf external/stb external/opensimplex)
        target_compile_options(opticraft_skeleton_spider_riding_pose_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_skeleton_spider_riding_pose_test PRIVATE -Wl,--gc-sections)
        target_link_libraries(opticraft_skeleton_spider_riding_pose_test PRIVATE OptiAnim::OptiAnim ${CMAKE_DL_LIBS})
        opticraft_enable_test_assertions(opticraft_skeleton_spider_riding_pose_test)
        add_test(NAME skeleton_spider_riding_pose COMMAND opticraft_skeleton_spider_riding_pose_test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
    endif()
endif()

if(BUILD_TESTING AND UNIX AND NOT APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_executable(opticraft_web_rider_checkpoint_test tests/web_rider_checkpoint.cpp
        src/world/storage/World_File.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_web_rider_checkpoint_test PRIVATE src)
    target_compile_options(opticraft_web_rider_checkpoint_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(opticraft_web_rider_checkpoint_test PRIVATE -Wl,--gc-sections)
    target_link_libraries(opticraft_web_rider_checkpoint_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_web_rider_checkpoint_test)
    add_test(NAME web_rider_checkpoint COMMAND opticraft_web_rider_checkpoint_test "${CMAKE_CURRENT_BINARY_DIR}/web_rider_worlds")
endif()

if(BUILD_TESTING)
    add_executable(opticraft_bird_raid_rules_test tests/bird_raid_rules.cpp)
    target_include_directories(opticraft_bird_raid_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_bird_raid_rules_test)
    add_test(NAME bird_raid_rules COMMAND opticraft_bird_raid_rules_test)
    if(UNIX AND NOT APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_executable(opticraft_bird_rider_pose_test tests/integration/bird_rider_pose.cpp
            src/mobs/Mob.cpp src/mobs/Mob_Model.cpp src/rendering/atlas/Texture.cpp
            src/utils/logging/Logger.cpp external/glad/src/gl.c)
        target_include_directories(opticraft_bird_rider_pose_test PRIVATE
            src external/glad/include external/cgltf external/stb external/opensimplex)
        target_compile_options(opticraft_bird_rider_pose_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_bird_rider_pose_test PRIVATE -Wl,--gc-sections)
        target_link_libraries(opticraft_bird_rider_pose_test PRIVATE OptiAnim::OptiAnim ${CMAKE_DL_LIBS})
        opticraft_enable_test_assertions(opticraft_bird_rider_pose_test)
        add_test(NAME bird_rider_pose COMMAND opticraft_bird_rider_pose_test WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

        add_executable(opticraft_bird_raid_world_settings_test tests/bird_raid_world_settings.cpp
            src/world/storage/World_File.cpp src/utils/logging/Logger.cpp)
        target_include_directories(opticraft_bird_raid_world_settings_test PRIVATE src)
        target_compile_options(opticraft_bird_raid_world_settings_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_bird_raid_world_settings_test PRIVATE -Wl,--gc-sections)
        target_link_libraries(opticraft_bird_raid_world_settings_test PRIVATE Threads::Threads)
        opticraft_enable_test_assertions(opticraft_bird_raid_world_settings_test)
        add_test(NAME bird_raid_world_settings COMMAND opticraft_bird_raid_world_settings_test)
    endif()
endif()

if(BUILD_TESTING)
    add_executable(opticraft_storm_raid_state_test tests/storm_raid_state.cpp)
    target_include_directories(opticraft_storm_raid_state_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_storm_raid_state_test)
    add_test(NAME storm_raid_state COMMAND opticraft_storm_raid_state_test)
    add_executable(opticraft_storm_raid_rules_test tests/storm_raid_rules.cpp)
    target_include_directories(opticraft_storm_raid_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_storm_raid_rules_test)
    add_test(NAME storm_raid_rules COMMAND opticraft_storm_raid_rules_test)
    if(UNIX AND NOT APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_executable(opticraft_storm_mount_models_test tests/integration/storm_mount_models.cpp
            src/mobs/Mob.cpp src/mobs/Mob_Model.cpp src/rendering/atlas/Texture.cpp
            src/utils/logging/Logger.cpp external/glad/src/gl.c)
        target_include_directories(opticraft_storm_mount_models_test PRIVATE
            src external/glad/include external/cgltf external/stb external/opensimplex)
        target_compile_options(opticraft_storm_mount_models_test PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(opticraft_storm_mount_models_test PRIVATE -Wl,--gc-sections)
        target_link_libraries(opticraft_storm_mount_models_test PRIVATE OptiAnim::OptiAnim ${CMAKE_DL_LIBS})
        opticraft_enable_test_assertions(opticraft_storm_mount_models_test)
        add_test(NAME storm_mount_models COMMAND opticraft_storm_mount_models_test WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
    endif()
endif()

if(BUILD_TESTING AND UNIX AND NOT APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_executable(opticraft_storm_raid_world_settings_test tests/storm_raid_world_settings.cpp
        src/world/storage/World_File.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_storm_raid_world_settings_test PRIVATE src)
    target_compile_options(opticraft_storm_raid_world_settings_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(opticraft_storm_raid_world_settings_test PRIVATE -Wl,--gc-sections)
    target_link_libraries(opticraft_storm_raid_world_settings_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_storm_raid_world_settings_test)
    add_test(NAME storm_raid_world_settings COMMAND opticraft_storm_raid_world_settings_test)

    add_executable(opticraft_player_burn_test tests/player_burn.cpp)
    target_include_directories(opticraft_player_burn_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_player_burn_test)
    add_test(NAME player_burn COMMAND opticraft_player_burn_test)
    add_executable(opticraft_player_burn_world_settings_test tests/player_burn_world_settings.cpp
        src/world/storage/World_File.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_player_burn_world_settings_test PRIVATE src)
    target_compile_options(opticraft_player_burn_world_settings_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(opticraft_player_burn_world_settings_test PRIVATE -Wl,--gc-sections)
    target_link_libraries(opticraft_player_burn_world_settings_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_player_burn_world_settings_test)
    add_test(NAME player_burn_world_settings COMMAND opticraft_player_burn_world_settings_test)

    add_executable(opticraft_player_blast_motion_test tests/player_blast_motion.cpp)
    target_include_directories(opticraft_player_blast_motion_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_player_blast_motion_test)
    add_test(NAME player_blast_motion COMMAND opticraft_player_blast_motion_test)

    add_executable(opticraft_player_swept_residency_test tests/player_swept_residency.cpp)
    target_include_directories(opticraft_player_swept_residency_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_player_swept_residency_test)
    add_test(NAME player_swept_residency COMMAND opticraft_player_swept_residency_test)
    add_executable(opticraft_player_axis_collision_test tests/player_axis_collision.cpp)
    target_include_directories(opticraft_player_axis_collision_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_player_axis_collision_test)
    add_test(NAME player_axis_collision COMMAND opticraft_player_axis_collision_test)

    add_executable(opticraft_bed_respawn_rules_test tests/bed_respawn_rules.cpp)
    target_include_directories(opticraft_bed_respawn_rules_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_bed_respawn_rules_test)
    add_test(NAME bed_respawn_rules COMMAND opticraft_bed_respawn_rules_test)
    add_executable(opticraft_bed_respawn_world_settings_test tests/bed_respawn_world_settings.cpp
        src/world/storage/World_File.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_bed_respawn_world_settings_test PRIVATE src)
    target_compile_options(opticraft_bed_respawn_world_settings_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(opticraft_bed_respawn_world_settings_test PRIVATE -Wl,--gc-sections)
    target_link_libraries(opticraft_bed_respawn_world_settings_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_bed_respawn_world_settings_test)
    add_test(NAME bed_respawn_world_settings COMMAND opticraft_bed_respawn_world_settings_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_melee_ember_test tests/melee_ember.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_melee_ember_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_melee_ember_test)
    add_test(NAME melee_ember COMMAND opticraft_melee_ember_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_bristle_ward_test tests/bristle_ward.cpp)
    target_include_directories(opticraft_bristle_ward_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_bristle_ward_test)
    add_test(NAME bristle_ward COMMAND opticraft_bristle_ward_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_melee_specialty_test tests/melee_specialty.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_melee_specialty_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_melee_specialty_test)
    add_test(NAME melee_specialty COMMAND opticraft_melee_specialty_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_stone_oath_test tests/stone_oath.cpp
        src/entities/player/Inventory.cpp src/entities/effects/Status_Effects.cpp
        src/world/blocks/Block_Entity.cpp src/utils/text/Json.cpp src/utils/logging/Logger.cpp
        src/utils/binary/Binary_Json.cpp src/world/crafting/Crop_Manager.cpp)
    target_include_directories(opticraft_stone_oath_test PRIVATE src external/glad/include external/opensimplex)
    target_compile_options(opticraft_stone_oath_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(opticraft_stone_oath_test PRIVATE -Wl,--gc-sections)
    opticraft_enable_test_assertions(opticraft_stone_oath_test)
    add_test(NAME stone_oath COMMAND opticraft_stone_oath_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_fading_trace_test tests/fading_trace.cpp
        src/entities/player/Inventory.cpp src/entities/effects/Status_Effects.cpp
        src/world/blocks/Block_Entity.cpp src/utils/text/Json.cpp src/utils/logging/Logger.cpp
        src/utils/binary/Binary_Json.cpp src/world/crafting/Crop_Manager.cpp)
    target_include_directories(opticraft_fading_trace_test PRIVATE src external/glad/include external/opensimplex)
    target_compile_options(opticraft_fading_trace_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(opticraft_fading_trace_test PRIVATE -Wl,--gc-sections)
    opticraft_enable_test_assertions(opticraft_fading_trace_test)
    add_test(NAME fading_trace COMMAND opticraft_fading_trace_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_beacon_arrow_test tests/beacon_arrow.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_beacon_arrow_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_beacon_arrow_test)
    add_test(NAME beacon_arrow COMMAND opticraft_beacon_arrow_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_updraft_test tests/updraft.cpp src/entities/effects/Status_Effects.cpp)
    target_include_directories(opticraft_updraft_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_updraft_test)
    add_test(NAME updraft COMMAND opticraft_updraft_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_ocean_salvage_test tests/ocean_salvage_layout.cpp src/world/structures/Ocean_Layout.cpp)
    target_include_directories(opticraft_ocean_salvage_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_ocean_salvage_test)
    add_test(NAME ocean_salvage_layout COMMAND opticraft_ocean_salvage_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_ocean_salvage_world_settings_test tests/ocean_salvage_world_settings.cpp
        src/world/storage/World_File.cpp src/core/game/World_Catalog.cpp src/world/dimensions/Dimension.cpp
        src/utils/text/Json.cpp src/utils/text/Localization.cpp src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_ocean_salvage_world_settings_test PRIVATE src external/glad/include external/opensimplex)
    target_compile_options(opticraft_ocean_salvage_world_settings_test PRIVATE -pthread -ffunction-sections -fdata-sections)
    target_link_options(opticraft_ocean_salvage_world_settings_test PRIVATE -pthread -Wl,--gc-sections)
    opticraft_enable_test_assertions(opticraft_ocean_salvage_world_settings_test)
    add_test(NAME ocean_salvage_world_settings COMMAND opticraft_ocean_salvage_world_settings_test)
endif()


if(BUILD_TESTING)
    add_executable(opticraft_bastion_foundry_test tests/bastion_foundry.cpp src/world/blocks/Block_Shapes.cpp)
    target_include_directories(opticraft_bastion_foundry_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_bastion_foundry_test)
    add_test(NAME bastion_foundry_route COMMAND opticraft_bastion_foundry_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_bastion_foundry_world_settings_test tests/bastion_foundry_world_settings.cpp
        src/world/storage/World_File.cpp src/core/game/World_Catalog.cpp src/world/dimensions/Dimension.cpp
        src/utils/text/Json.cpp src/utils/text/Localization.cpp src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_bastion_foundry_world_settings_test PRIVATE src external/glad/include external/opensimplex)
    target_compile_options(opticraft_bastion_foundry_world_settings_test PRIVATE -pthread -ffunction-sections -fdata-sections)
    target_link_options(opticraft_bastion_foundry_world_settings_test PRIVATE -pthread -Wl,--gc-sections)
    opticraft_enable_test_assertions(opticraft_bastion_foundry_world_settings_test)
    add_test(NAME bastion_foundry_world_settings COMMAND opticraft_bastion_foundry_world_settings_test)
endif()


if(BUILD_TESTING)
    add_executable(opticraft_rift_pass_route_test tests/rift_pass_route.cpp src/world/blocks/Block_Shapes.cpp)
    target_include_directories(opticraft_rift_pass_route_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_rift_pass_route_test)
    add_test(NAME rift_pass_route COMMAND opticraft_rift_pass_route_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_rift_pass_world_settings_test tests/rift_pass_world_settings.cpp
        src/world/storage/World_File.cpp src/core/game/World_Catalog.cpp src/world/dimensions/Dimension.cpp
        src/utils/text/Json.cpp src/utils/text/Localization.cpp src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_rift_pass_world_settings_test PRIVATE src external/glad/include external/opensimplex)
    target_compile_options(opticraft_rift_pass_world_settings_test PRIVATE -pthread -ffunction-sections -fdata-sections)
    target_link_options(opticraft_rift_pass_world_settings_test PRIVATE -pthread -Wl,--gc-sections)
    opticraft_enable_test_assertions(opticraft_rift_pass_world_settings_test)
    add_test(NAME rift_pass_world_settings COMMAND opticraft_rift_pass_world_settings_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_marsh_hut_test tests/marsh_hut.cpp)
    target_include_directories(opticraft_marsh_hut_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_marsh_hut_test)
    add_test(NAME marsh_hut_rules_and_save COMMAND opticraft_marsh_hut_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_marsh_hut_settings_test tests/marsh_hut_world_settings.cpp
        src/world/storage/World_File.cpp src/core/game/World_Catalog.cpp src/world/dimensions/Dimension.cpp
        src/utils/text/Json.cpp src/utils/text/Localization.cpp src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_marsh_hut_settings_test PRIVATE src external/glad/include external/opensimplex)
    target_compile_options(opticraft_marsh_hut_settings_test PRIVATE -pthread -ffunction-sections -fdata-sections)
    target_link_options(opticraft_marsh_hut_settings_test PRIVATE -pthread -Wl,--gc-sections)
    opticraft_enable_test_assertions(opticraft_marsh_hut_settings_test)
    add_test(NAME marsh_hut_world_settings COMMAND opticraft_marsh_hut_settings_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_village_watch_test tests/village_watch.cpp)
    target_include_directories(opticraft_village_watch_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_village_watch_test)
    add_test(NAME village_watch_rules_and_save COMMAND opticraft_village_watch_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_village_watch_settings_test tests/village_watch_world_settings.cpp
        src/world/storage/World_File.cpp src/core/game/World_Catalog.cpp src/world/dimensions/Dimension.cpp
        src/utils/text/Json.cpp src/utils/text/Localization.cpp src/utils/binary/Binary_Json.cpp src/utils/logging/Logger.cpp)
    target_include_directories(opticraft_village_watch_settings_test PRIVATE src external/glad/include external/opensimplex)
    target_compile_options(opticraft_village_watch_settings_test PRIVATE -pthread -ffunction-sections -fdata-sections)
    target_link_options(opticraft_village_watch_settings_test PRIVATE -pthread -Wl,--gc-sections)
    opticraft_enable_test_assertions(opticraft_village_watch_settings_test)
    add_test(NAME village_watch_world_settings COMMAND opticraft_village_watch_settings_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_survey_enlarge_test tests/survey_enlarge.cpp src/entities/player/Inventory.cpp)
    target_include_directories(opticraft_survey_enlarge_test PRIVATE src)
    target_compile_options(opticraft_survey_enlarge_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(opticraft_survey_enlarge_test PRIVATE -Wl,--gc-sections)
    opticraft_enable_test_assertions(opticraft_survey_enlarge_test)
    add_test(NAME survey_enlarge COMMAND opticraft_survey_enlarge_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_sporeback_provision_test tests/sporeback_provision.cpp src/entities/player/Inventory.cpp)
    target_include_directories(opticraft_sporeback_provision_test PRIVATE src)
    target_compile_options(opticraft_sporeback_provision_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(opticraft_sporeback_provision_test PRIVATE -Wl,--gc-sections)
    opticraft_enable_test_assertions(opticraft_sporeback_provision_test)
    add_test(NAME sporeback_provision COMMAND opticraft_sporeback_provision_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_mob_spatial_owner_phase_test tests/mob_spatial_owner_phase.cpp)
    target_include_directories(opticraft_mob_spatial_owner_phase_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_mob_spatial_owner_phase_test)
    add_test(NAME mob_spatial_owner_phase COMMAND opticraft_mob_spatial_owner_phase_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_far_terrace_cover_test tests/far_terrace_cover.cpp)
    target_include_directories(opticraft_far_terrace_cover_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_far_terrace_cover_test)
    add_test(NAME far_terrace_cover COMMAND opticraft_far_terrace_cover_test)
endif()

if(BUILD_TESTING)
    add_executable(opticraft_orgasm_far_river_detail_test tests/orgasm_far_river_detail.cpp)
    target_include_directories(opticraft_orgasm_far_river_detail_test PRIVATE src)
    target_link_libraries(opticraft_orgasm_far_river_detail_test PRIVATE Threads::Threads)
    opticraft_enable_test_assertions(opticraft_orgasm_far_river_detail_test)
    add_test(NAME orgasm_far_river_detail COMMAND opticraft_orgasm_far_river_detail_test)
endif()
