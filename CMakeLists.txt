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
        ${SRC_DIR}/core/game/Game_Input.cpp
        ${SRC_DIR}/core/game/Game_Settings.cpp
        ${SRC_DIR}/core/game/Game_World.cpp
        ${SRC_DIR}/core/game/Game_Panels.cpp
        ${SRC_DIR}/core/game/Game_Ticks.cpp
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
                    worldgen_village_cells.comp worldgen_village_probe_plan.comp worldgen_village_probe_resolve.comp worldgen_village_layout_atlas.comp worldgen_village_compose_local.comp worldgen_decor_trees.comp worldgen_decor_glowwood.comp worldgen_decor_scene.comp worldgen_decor_columns.comp worldgen_decor_rivers.comp worldgen_decor_cave_stamps.comp worldgen_decor_cave_prepare.comp worldgen_decor_cave_carve.comp worldgen_decor_cave_resolve.comp worldgen_ocean_columns.comp worldgen_flora_columns.comp worldgen_sky_columns.comp worldgen_sky_decor.comp worldgen_sky_apply.comp worldgen_river_smooth_fp32.comp worldgen_cave_prepare.comp worldgen_cave_carve_generated.comp worldgen_region_height.comp worldgen_river_graph.comp worldgen_cave_stamps.comp worldgen_climate.comp worldgen_terrain.comp worldgen_layers.comp worldgen_layer_merge.comp worldgen_cave_carve.comp worldgen_cave_resolve.comp worldgen_cave_pack.comp worldgen_cave_batch_carve.comp worldgen_cave_batch_resolve.comp worldgen_cave_batch_pack.comp worldgen_river_height.comp worldgen_river_smooth.comp worldgen_river_resolve.comp worldgen_river_profile.comp worldgen_river_pack.comp worldgen_river_compact_resolve.comp worldgen_river_compact_profile.comp worldgen_river_column_resolve.comp worldgen_river_column_merge.comp worldgen_material_input.comp worldgen_cave_batch_column_pack.comp worldgen_cave_column_merge.comp worldgen_material.comp worldgen_template_overlay.comp worldgen_tree_select.comp worldgen_tree_compact.comp worldgen_village_layout.comp worldgen_village_sites.comp worldgen_village_compact.comp worldgen_village_tile_pack.comp worldgen_village_sites_sample.comp worldgen_village_layout_sample.comp worldgen_village_result_count.comp worldgen_village_result_offsets.comp worldgen_village_result_emit.comp worldgen_village_overlay_filter.comp worldgen_village_overlay_tile_bins.comp worldgen_village_overlay_apply.comp worldgen_village_snapshot_compare.comp worldgen_village_snapshot_audit.comp worldgen_overlay.comp voxel_misc_count.comp voxel_misc_emit.comp
                    voxel_misc.vert voxel_misc.frag
                    voxel_textured.vert voxel_textured.frag
                    minimap_surface.comp voxel_count.comp voxel_emit.comp voxel_finalize.comp
                    voxel_publish.comp voxel_cull.comp voxel_misc_cull.comp voxel_hiz_build.comp voxel_hiz.comp voxel_alpha_sort.comp
                    voxel_debug.vert voxel_debug.frag ui.vert ui.frag vignette.vert vignette.frag post.frag sky.frag item.vert item.frag entity.vert entity.frag)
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
    add_executable(opticraft_airfoil_flight_test tests/airfoil_flight.cpp)
    target_include_directories(opticraft_airfoil_flight_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_airfoil_flight_test)
    add_test(NAME airfoil_flight COMMAND opticraft_airfoil_flight_test)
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
    add_executable(opticraft_square_chunk_window_test tests/square_chunk_window.cpp)
    target_include_directories(opticraft_square_chunk_window_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_square_chunk_window_test)
    add_test(NAME square_chunk_window COMMAND opticraft_square_chunk_window_test)
endif()
if(BUILD_TESTING)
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

    add_executable(opticraft_liquid_bucket_test tests/liquid_bucket.cpp)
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

    add_executable(opticraft_torch_mount_test tests/torch_mount.cpp src/world/blocks/Block_Shapes.cpp)
    target_include_directories(opticraft_torch_mount_test PRIVATE src)
    opticraft_enable_test_assertions(opticraft_torch_mount_test)
    add_test(NAME torch_mount COMMAND opticraft_torch_mount_test)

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
