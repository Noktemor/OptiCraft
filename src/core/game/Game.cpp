#include "entities/effects/Environment_Damage.h"
#include "mobs/Effect_Particles.h"
#include <thread>
#include "entities/hostile/Hostile_Extras.h"
//
// Created by noktemor on 11.02.2026.
//

#include "utils/configs/Config_Capture.h"
#include "utils/configs/Config_Camera.h"
#include "utils/configs/Config_Effects.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_Window.h"
#include "utils/configs/Config_World.h"
#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"
#include "world/blocks/Bed_Mechanics.h"
#include "world/structures/Dungeon_Layout.h"
#include "world/structures/Dungeon_Loot.h"
#include "world/structures/Mine_Layout.h"
#include "world/structures/Mine_Loot.h"
#include "world/structures/Temple_Layout.h"
#include "world/structures/Temple_Loot.h"
#include "world/structures/Ocean_Layout.h"
#include "world/structures/Fortress_Layout.h"
#include "world/structures/Fortress_Loot.h"
#include "world/structures/Ocean_Loot.h"
#include "world/generation/Tree_Pack.h"
#include "core/app/Application.h"
#include "hud/layouts/Panel_Layouts.h"
#include "utils/text/Localization.h"
#include "utils/text/Utf8.h"
#include "commands/Command_System.h"
#include "world/portals/Portal_Placement.h"
#include "world/portals/Portal_Ignition.h"
#include "math/Math_Helpers.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "utils/logging/Logger.h"
#include "world/crafting/Smelting.h"
#include "world/enchanting/Enchanting.h"
#include "world/logic/Logic_Manager.h"
#include "world/logic/Copper_Wire_Visual.h"
#include "world/logic/Hopper.h"
#include "world/logic/Copper_Automation.h"
#include "utils/configs/Config_Items.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "rendering/Frustum.h"
#include <iostream>
#include <cmath>
#include <random>
#include <ctime>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "world/storage/Region_File.h"
#include "entities/effects/Status_Effects.h"
#include <optional>
#include <string_view>
#include <iomanip>
#include <limits>
#include <chrono>
#if defined(__linux__)
#include <unistd.h>
#endif

// F3 diagnostics: reading /proc every frame is unnecessary at high FPS.
static float process_rss_mib() {
#if defined(__linux__)
    static auto last_sample = std::chrono::steady_clock::time_point{};
    static float last_mib = -1.0f;
    const auto now = std::chrono::steady_clock::now();
    if (last_sample != std::chrono::steady_clock::time_point{} &&
        now - last_sample < std::chrono::seconds(1)) return last_mib;
    last_sample = now;
    std::ifstream statm("/proc/self/statm");
    unsigned long total_pages = 0, resident_pages = 0;
    if (statm >> total_pages >> resident_pages) {
        const long page_size = sysconf(_SC_PAGESIZE);
        if (page_size > 0) last_mib = static_cast<float>(
            static_cast<double>(resident_pages) * static_cast<double>(page_size) / (1024.0 * 1024.0));
    }
    return last_mib;
#else
    return -1.0f;
#endif
}

static Block_Types Game_Leaf_Sapling(Block_Types leaves);

// Строка для F3: "Effects: Regeneration 1 (7s), Speed 2 (21s)". Пусто, если эффектов нет.
static std::string describe_effects(const Status_Effects& effects) {
    if (effects.empty()) return {};
    std::string out = "Effects:";
    bool first = true;
    for (const Effect_Slot& slot : effects.slots()) {
        out += first ? " " : ", ";
        first = false;
        out += effect_name(slot.effect);
        out += " " + std::to_string(slot.amplifier + 1);
        out += " (" + std::to_string(static_cast<int>(std::ceil(slot.remaining))) + "s)";
    }
    return out;
}

namespace {
Audio::Sound audio_material(Block_Types type) {
    using S=Audio::Sound;using B=Block_Types;
    switch(type){case B::Grass:case B::Dirt:case B::Moss:case B::Oak_Leaf:case B::Farmland:case B::Farmland_Wet: return S::Grass;
    case B::Sand:case B::Red_Sand:return S::Sand;
    case B::Gravel:return S::Gravel;
    case B::Snow_Block:return S::Snow;
    case B::White_Wool:return S::Cloth;
    case B::Water:return S::Splash;
    case B::Lava:return S::Lava;
    case B::Mud:return S::Mud;
    case B::Slime_Block:return S::Slime;
    case B::Cave_Crystal:return S::Crystal;
    default:break;}
    // Registry names also cover data-defined blocks without changing block IDs.
    const auto& n=get_block_props(type).name;
    auto has=[&](const char* text){return n.find(text)!=std::string::npos;};
    if(has("Log")||has("Plank")||has("Wood")||has("Chest")||has("Door"))return S::Wood;
    if(has("Leaves")||has("Grass")||has("Flower")||has("Sapling"))return S::Grass;
    if(has("Iron")||has("Gold Block")||has("Copper"))return S::Metal;
    if(has("Glass"))return S::Glass;
    if(has("Ice"))return S::Ice;
    if(has("Wool")||has("Carpet"))return S::Cloth;
    if(has("Snow"))return S::Snow;
    return S::Stone;
}
// Audio probes only published CPU grids; no generator invocation or chunk pinning.
const Chunk* audio_chunk(const Chunk_Manager& chunks,glm::ivec3 p,glm::ivec3& local){
    if(p.y<Config::world_min_y||p.y>Config::world_max_y)return nullptr;
    const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
    local=p-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
    return chunks.get_chunk(c.x,c.y,c.z);
}
}

Game::Game(int width, int height, const std::string& title)
    : m_is_running(false)
    , m_delta_time(0.0f)
    , m_last_frame_time(0.0f)
    , m_generation_folder("Classic")
{
    LOG_INFO("Creating Game instance...");
}

Game::~Game() {
    shutdown();
}

bool Game::initialize() {
    LOG_INFO("Initializing Game...");

    m_window_ptr = std::make_unique<Window>(
        Config::default_window_width,
        Config::default_window_height,
        Config::default_window_title
    );

    bool try_vulkan = false;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    const char* renderer = std::getenv("OPTICRAFT_RENDERER");
    try_vulkan = !renderer || std::string_view(renderer) != "opengl";
#endif
    if (!m_window_ptr->initialize(try_vulkan)) {
        LOG_ERROR("Failed to initialize window");
        return false;
    }

    m_input_ptr = std::make_unique<Input_Manager>(m_window_ptr->get_glfw_ptr());
    m_window_ptr->set_cursor_mode(GLFW_CURSOR_NORMAL);

    m_window_ptr->set_mouse_callback([this](double x, double y) {
        m_input_ptr->update_mouse(x, y);
    });

    // Текстовый ввод: чат и поля экранов (символы приходят уже с учётом раскладки и Shift).
    m_window_ptr->set_char_callback([this](unsigned int codepoint) {
        on_text_char(codepoint);
    });
    m_window_ptr->set_scroll_callback([this](double, double y) {
        m_input_ptr->add_scroll(y);
    });

    m_camera_ptr = std::make_unique<Camera>(
        glm::vec3(8.0f, 20.0f, 8.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        -90.0f,
        -30.0f
    );

    m_renderer_ptr = std::make_unique<Renderer>();

    // Обязан отработать ДО первого обращения к Block_Registry ниже — она резолвит
    // текстуры блоков (atlas+имя спрайта из blocks.json) через уже загруженные атласы.
    // Требует живого GL-контекста (грузит реальные PNG в текстуры), поэтому строго
    // после m_window_ptr->initialize() выше.
    if (Atlas_Registry::get_instance().load_all("assets/atlases") == 0) {
        LOG_ERROR("No atlases loaded from assets/atlases — nothing will render correctly");
        return false;
    }

    // Триггерим загрузку blocks.json прямо здесь (Block_Registry — ленивый синглтон,
    // конструируется при первом обращении) — важно сделать это ПОСЛЕ атласов выше.
    Block_Registry::get_instance();



    // Preload the immutable tree template archive before any chunk workers begin.
    // Generation/plant growth read it without I/O or locking; missing/corrupt archive
    // automatically uses the existing procedural Tree_Generator implementation.
    const Tree_Pack& tree_pack = Tree_Pack::instance();
    if (!tree_pack.enabled()) {
        LOG_INFO("Tree pack disabled (OPTICRAFT_TREE_PACK=on to try it)");
    } else if (tree_pack.valid()) {
        LOG_INFO("Tree pack ready: " + std::to_string(tree_pack.template_count()) + " variants");
    } else {
        LOG_WARN("Tree pack unavailable: using procedural tree fallback");
    }

    if (!m_renderer_ptr->initialize("blocks_main")) {
        LOG_ERROR("Failed to initialize renderer");
        return false;
    }

    m_hud_ptr = std::make_unique<Hud>();
    if (!m_hud_ptr->initialize()) {
        LOG_ERROR("Failed to initialize HUD");
        return false;
    }

    load_options();
    if(m_audio.initialize()) LOG_INFO("Audio: OpenAL positional sound enabled");
    else LOG_WARN("Audio: OpenAL or playback device unavailable; continuing silently");
    bool selected_vulkan = false;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (m_window_ptr->vulkan_candidate()) {
        try {
            m_vulkan_game_mirror = std::make_unique<OptiCraft::Vulkan::VulkanGameMirror>();
            m_vulkan_game_mirror->initialize(m_window_ptr->vulkan_candidate(), Block_Registry::get_instance());
            m_vulkan_chunk_feed.setTrackedBudget(m_vulkan_game_mirror->residentCapacity());
            m_vulkan_chunk_feed.setMeshKinds(m_vulkan_game_mirror->meshKinds());
            set_vulkan_chunk_sink(m_vulkan_game_mirror->uploadSink(),m_vulkan_game_mirror->evictSink(),
                                  m_vulkan_game_mirror->snapshotLeaseSink());
            m_hud_ptr->set_ui_sink([this](std::span<const Hud::Ui_Vertex> v,bool blocks){m_vulkan_game_mirror->submitUi(v,blocks);});
            selected_vulkan = true;
            LOG_INFO(std::string("Primary renderer: Vulkan / ")+m_vulkan_game_mirror->gpuName()+
                (m_vulkan_game_mirror->compactDraws()?" / compact indirect":" / fixed indirect"));
        } catch (const std::exception& e) {
            LOG_WARN(std::string("Vulkan initialization failed, using OpenGL: ")+e.what());
            m_hud_ptr->set_ui_sink({});set_vulkan_chunk_sink({},{});m_vulkan_game_mirror.reset();
        }
    }
#endif
    m_window_ptr->select_vulkan(selected_vulkan);
    // Defer migration of a legacy Vulkan radius until GPU-owned world startup
    // succeeds. A Vulkan device without GPU worldgen must retain the old CPU
    // draw distance instead of silently shrinking it.
    apply_render_distances();
    m_input_ptr->rebind_window(m_window_ptr->get_glfw_ptr());
    if (!selected_vulkan) LOG_INFO("Primary renderer: OpenGL");

    // Мир не создаётся при старте: игрок сначала выбирает/создаёт его в меню.
    m_application_ptr = std::make_unique<Application>(*this);
    m_application_ptr->initialize();

    m_is_running = true;
    register_tick_systems();
    LOG_INFO("Game initialized successfully");
    return true;
}

void Game::run() {
    LOG_INFO("Starting game loop...");
    m_last_frame_time = glfwGetTime();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    uint64_t lastVulkanPresented=0;
#endif

    while (m_is_running && !m_window_ptr->should_close()) {
        OC_ZONE("Frame");
        const double current_time = glfwGetTime();
        m_sim_frame_delta = std::max(0.0, current_time - m_last_frame_time);
        const float raw_frame_delta = static_cast<float>(m_sim_frame_delta);
        const float raw_frame_ms = raw_frame_delta * 1000.0f;
        m_last_raw_frame_ms = raw_frame_ms;
        m_delta_time = raw_frame_delta;
        m_last_frame_time = current_time;
        // Only simulation/physics delta is clamped. FPS/TPS accounting below uses real elapsed time.
        m_delta_time = std::clamp(m_delta_time, 0.0f, 0.1f);

        // Настоящее время кадра (без обрезки clamp выше), чтобы редкие просадки были видны в F3+F4.
        if (m_frame_window_count == 0) {
            m_frame_window_min_ms = raw_frame_ms;
            m_frame_window_max_ms = raw_frame_ms;
        } else {
            m_frame_window_min_ms = std::min(m_frame_window_min_ms, raw_frame_ms);
            m_frame_window_max_ms = std::max(m_frame_window_max_ms, raw_frame_ms);
        }
        m_frame_window_sum_ms += raw_frame_ms;
        m_frame_window_count++;

        m_fps_frame_count++;
        // Do not use the clamped simulation delta here: that capped the FPS display at 10
        // whenever a real frame took 100 ms or longer.
        m_fps_update_timer += raw_frame_delta;
        if (m_fps_update_timer >= 1.0f) {
            m_current_fps = static_cast<float>(m_fps_frame_count) / m_fps_update_timer;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
            if(m_vulkan_game_mirror){
                const auto n=m_vulkan_game_mirror->framesPresented();
                m_current_fps=float(n-lastVulkanPresented)/m_fps_update_timer;
                lastVulkanPresented=n;
                const auto& mesh=m_vulkan_game_mirror->meshStats();
                std::cout << "\r[FPSCOUNTER] FPS: " << static_cast<int>(m_current_fps)
                    << " | VK resident " << m_vulkan_game_mirror->residentCount() << '/' << m_vulkan_game_mirror->residentCapacity()
                    << " | selected " << m_vulkan_chunk_feed.selectedCount() << " air skip " << m_vulkan_chunk_feed.remoteAirSkipped()
                    << " | light pilot/Q/recorded " << m_vulkan_chunk_feed.lightPilotSelected()
                    << '/' << m_vulkan_game_mirror->residentLightPending()
                    << '/' << m_vulkan_game_mirror->residentLightRecordedCores()
                    << " | upload Q " << m_vulkan_game_mirror->pendingUploads()
                    << " | voxel copy/fill/reuse/inline KiB " << (m_vulkan_game_mirror->uploadStats().copiedBytes/1024)
                    << '/' << (m_vulkan_game_mirror->uploadStats().filledBytes/1024)
                    << '/' << (m_vulkan_game_mirror->uploadStats().reusedBytes/1024)
                    << '/' << (m_vulkan_game_mirror->uploadStats().inlineBytes/1024)
                    << " overlay GPU KiB " << (m_vulkan_game_mirror->uploadStats().overlayReusedBytes/1024)
                    << " | voxel dense KiB " << (m_vulkan_game_mirror->denseVoxelBytes()/1024)
                    << " allocated KiB " << (m_vulkan_game_mirror->voxelAllocatedBytes()/1024)
                    << " grows " << m_vulkan_game_mirror->voxelGrowthCount()
                    << " shrinks " << m_vulkan_game_mirror->voxelShrinkCount()
                    << " migrated KiB " << (m_vulkan_game_mirror->uploadStats().migratedBytes/1024)
                    << " admission misses " << m_vulkan_game_mirror->voxelAdmissionMisses()
                    << " | mesh Q " << m_vulkan_game_mirror->pendingMeshes()
                    << " flight " << m_vulkan_game_mirror->inFlightMeshes()
                    << " | opaque cache " << mesh.opaqueCacheHits << " / overflow " << mesh.opaqueCacheOverflow
                    << " | fast mesh " << mesh.fastJobs << " fallback " << mesh.fastFallbacks
                    << " reserve miss " << mesh.fastReservationMisses << " mixed " << mesh.fastMixedJobs << " misc overflow " << mesh.fastMiscOverflow
                    << " | published " << mesh.published << " stale " << mesh.stale
                    << " | edit mesh started/published " << mesh.interactiveStarted << '/' << mesh.interactivePublished
                    << " | alloc fail " << mesh.allocationFailures << " retry " << mesh.allocationRetries << " | overflow " << mesh.overflow
                    << " | mesh GPU " << m_vulkan_game_mirror->lastMeshGpuMs() << " ms"
                    << " | GPU total/cull/alpha/hiz " << m_vulkan_game_mirror->gpuTimes()[0] << '/' << m_vulkan_game_mirror->gpuTimes()[1] << '/' << m_vulkan_game_mirror->gpuTimes()[2] << '/' << m_vulkan_game_mirror->gpuTimes()[3] << " ms"
                    << " | misc reuse " << m_vulkan_game_mirror->reusedMiscCommands()
                    << " | opaque reuse " << m_vulkan_game_mirror->reusedOpaqueCommands()
                    << " | CPU update/render " << m_last_update_cpu_ms << '/' << m_last_render_cpu_ms << " ms"
                    << " | entity draw/single/culled " << m_vulkan_game_mirror->entityStats().drawCalls
                    << '/' << m_vulkan_game_mirror->entityStats().unbatchedDrawCalls
                    << '/' << m_vulkan_game_mirror->entityStats().culled
                    << " | item upload/source B " << m_vulkan_game_mirror->itemStats().uploadBytes
                    << '/' << m_vulkan_game_mirror->itemStats().sourceBytes
                    << " | budget " << m_vulkan_game_mirror->workBudget();
                const auto memory=m_vulkan_game_mirror->deviceMemoryUsage();
                std::cout << " | GPU alloc total/local/used/budget MiB " << (memory.total()>>20) << '/' << (memory.local()>>20) << '/' << (memory.localUsed()>>20) << '/' << (memory.localBudget()>>20)
                    << " (" << (memory.driverBudget?"driver":"heap") << ") #" << memory.allocations;
                if(m_vulkan_game_mirror->ownedCapacity()){
                    const auto& grants=m_vulkan_game_mirror->ownedGrants();
                    std::cout << " | owned " << m_vulkan_game_mirror->ownedCount() << '/' << m_vulkan_game_mirror->ownedCapacity()
                        << " pressure " << m_vulkan_game_mirror->ownedPressure()
                        << " quota ms " << m_vulkan_game_mirror->ownedQuotaMs()
                        << " grants G/M/B/S/T " << grants[0] << '/' << grants[1] << '/' << grants[2] << '/' << grants[3] << '/' << grants[4];
                }
                std::cout << "      " << std::flush;
            }else
#endif
            std::cout << "\r[FPSCOUNTER] FPS: " << static_cast<int>(m_current_fps) << "      " << std::flush;

            m_last_frame_min_ms = m_frame_window_min_ms;
            m_last_frame_max_ms = m_frame_window_max_ms;
            m_last_frame_avg_ms = m_frame_window_sum_ms / static_cast<float>(m_frame_window_count);
            m_frame_window_sum_ms = 0.0f;
            m_frame_window_count = 0;

            const std::uint64_t ticks_now = m_tick.total_ticks();
            m_current_tps = static_cast<float>(ticks_now - m_tps_tick_mark) / m_fps_update_timer;
            m_tps_tick_mark = ticks_now;
            if (std::getenv("OPTICRAFT_TICK_TELEMETRY"))
                std::cout << "\n[TICK] tps=" << m_current_tps << " target=" << 20.0f * m_tick.speed()
                          << " total=" << ticks_now << " dropped=" << m_tick.dropped_ticks()
                          << " debt=" << m_tick.backlog_ticks() << " pending=" << m_tick.events().pending() << std::endl;

            m_fps_update_timer = 0.0f;
            m_fps_frame_count = 0;
        }

        { OC_ZONE("Frame: input polling"); m_input_ptr->update(); }
        const double update_begin = glfwGetTime();
        {
            OC_ZONE("Frame: input and simulation");
            m_application_ptr->handle_input();
            m_application_ptr->update(m_delta_time);
        }
        m_last_update_cpu_ms = static_cast<float>((glfwGetTime() - update_begin) * 1000.0);

        const double render_begin = glfwGetTime();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        try {
            if (!m_vulkan_game_mirror || m_vulkan_game_mirror->worldgenRuntime().frameSlotReady()) {
                const auto before = m_vulkan_game_mirror ? m_vulkan_game_mirror->framesPresented() : 0;
                if (m_vulkan_game_mirror) m_vulkan_game_mirror->beginGameFrame();
#endif
            { OC_ZONE("Frame: render submission"); m_application_ptr->render(); }
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
                if (m_vulkan_game_mirror) {
                    m_vulkan_game_mirror->present();
                    if (before == m_vulkan_game_mirror->framesPresented())
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            } else std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if(m_vulkan_game_mirror)m_vulkan_game_mirror->pumpWorldgen();
        } catch (const std::exception& e) {
            if (!m_vulkan_game_mirror) throw;
            LOG_WARN(std::string("Vulkan frame failed, switching to OpenGL: ")+e.what());
            switch_to_opengl();
            // Rebuild the frame through the old renderer before showing the fallback frame.
            m_application_ptr->render();
        }
#endif
        m_last_render_cpu_ms = static_cast<float>((glfwGetTime() - render_begin) * 1000.0);
        OC_PLOT("Frame CPU ms", raw_frame_ms);
        OC_PLOT("Update CPU ms", m_last_update_cpu_ms);
        OC_PLOT("Render CPU ms", m_last_render_cpu_ms);

        // Отладочный хук для автоматических скриншотов: если задана OPTICRAFT_SHOT_REQUEST и
        // такой файл существует, в нём лежит путь, куда сохранить кадр (PPM).
        if (const char* request = std::getenv("OPTICRAFT_SHOT_REQUEST"); request && !m_window_ptr->is_vulkan()) {
            std::ifstream in(request);
            std::string target;
            if (in && std::getline(in, target) && !target.empty()) {
                in.close();
                const int w = m_window_ptr->get_width(), h = m_window_ptr->get_height();
                std::vector<unsigned char> pixels(static_cast<size_t>(w) * h * 3);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
                std::ofstream out(target, std::ios::binary);
                out << "P6\n" << w << " " << h << "\n255\n";
                for (int y = h - 1; y >= 0; --y) {
                    out.write(reinterpret_cast<const char*>(pixels.data() + static_cast<size_t>(y) * w * 3),
                              static_cast<std::streamsize>(w) * 3);
                }
                out.close();
                std::filesystem::remove(request);
            }
        }

        // Отладочный хук: OPTICRAFT_CMDFILE — файл с командами (по строке, без '/'); выполняются
        // один раз, когда мир загружен, после чего файл удаляется.
        if (const char* cmd_file = std::getenv("OPTICRAFT_CMDFILE"); cmd_file && is_world_loaded() &&
            m_player_ptr && get_world_load_progress() >= 1.0f) {
            std::ifstream in(cmd_file);
            if (in) {
                std::vector<std::string> lines;
                std::string line;
                while (std::getline(in, line)) if (!line.empty()) lines.push_back(line);
                in.close();
                std::filesystem::remove(cmd_file);
                for (const std::string& command : lines) run_command(command);
            }
        }

        {
            OC_ZONE("Frame tail: GPU present (swap)");
            m_window_ptr->swap_buffers();
        }
        {
            OC_ZONE("Frame tail: window events (poll)");
            m_window_ptr->poll_events();
        }
        OC_FRAME_MARK;
    }

    shutdown();
}

bool Game::minimap_panel_open() const {return m_minimap.panel!=Minimap::Panel::None;}
void Game::handle_minimap_panel(){
    auto key=[&](int k){return m_input_ptr->is_key_pressed(k);};auto& m=m_minimap;
    if(key(GLFW_KEY_ESCAPE)||key(GLFW_KEY_U)||key(GLFW_KEY_F8)){m.panel=Minimap::Panel::None;save_options();set_gameplay_input_active(true);return;}
    auto select_mouse=[&](int n){if(n<=0)return false;auto size=get_window_size();auto cursor=get_cursor_position();int count=std::max(1,std::min(18,(size.y-105)/19));float width=std::min(540.f,size.x-24.f),x=(size.x-width)/2.f;
        if(m_input_ptr->get_scroll_delta()!=0)m.selection=std::clamp(m.selection+(m_input_ptr->get_scroll_delta()>0?-1:1)*3,0,n-1);
        if(!m_input_ptr->is_mouse_button_pressed(GLFW_MOUSE_BUTTON_LEFT)||cursor.x<x||cursor.x>x+width||cursor.y<52||cursor.y>=52+count*19)return false;
        int start=std::max(0,std::min(m.selection-count/2,std::max(0,n-count)));int index=start+int((cursor.y-52)/19);if(index>=n)return false;bool same=index==m.selection;m.selection=index;return same;
    };
    if(m.panel==Minimap::Panel::Settings){
        int n=int(m.settings_lines().size());if(select_mouse(n))m.adjust_setting(m.selection,1);if(key(GLFW_KEY_UP))m.selection=(m.selection+n-1)%n;if(key(GLFW_KEY_DOWN))m.selection=(m.selection+1)%n;
        if(key(GLFW_KEY_LEFT))m.adjust_setting(m.selection,-1);if(key(GLFW_KEY_RIGHT)||key(GLFW_KEY_ENTER))m.adjust_setting(m.selection,1);return;
    }
    auto p=m_player_ptr->get_position();if(key(GLFW_KEY_TAB))m.cycle_group(1);if(key(GLFW_KEY_S)){m.sort_order=(m.sort_order+1)%3;m.selection=0;}
    if(key(GLFW_KEY_B)){m.add_waypoint(p);return;}
    auto ordered=m.ordered_waypoints(p);int n=int(ordered.size());if(!n){m.selection=0;return;}
    m.selection=std::clamp(m.selection,0,n-1);select_mouse(n);if(key(GLFW_KEY_UP))m.selection=(m.selection+n-1)%n;if(key(GLFW_KEY_DOWN))m.selection=(m.selection+1)%n;
    const auto mark=*ordered[m.selection];
    if(key(GLFW_KEY_SPACE))m.edit_named(mark.name,[](auto& a){a.shown=!a.shown;});
    if(key(GLFW_KEY_G))m.edit_named(mark.name,[](auto& a){a.global=!a.global;});
    if(key(GLFW_KEY_C)){m.edit_named(mark.name,[](auto& a){constexpr uint32_t palette[]={0x55e5ed,0xe05aef,0xffda45,0xff5757,0x68da69,0xffffff};auto it=std::find(std::begin(palette),std::end(palette),a.color);a.color=it==std::end(palette)||++it==std::end(palette)?palette[0]:*it;});}
    if(key(GLFW_KEY_DELETE)){m.remove_named(mark.name);m.selection=std::max(0,m.selection-1);}
    if(key(GLFW_KEY_ENTER)&&m_game_mode==Game_Mode::Creative){m.panel=Minimap::Panel::None;set_gameplay_input_active(true);std::ostringstream cmd;cmd<<"waypoint tp "<<std::quoted(mark.name);run_command(cmd.str());}
    if(key(GLFW_KEY_F2)||key(GLFW_KEY_F3)||key(GLFW_KEY_F4)||key(GLFW_KEY_F5)){
        m.panel=Minimap::Panel::None;open_chat(true);std::ostringstream cmd;
        if(key(GLFW_KEY_F2))cmd<<"/waypoint rename "<<std::quoted(mark.name)<<' ';
        else if(key(GLFW_KEY_F3))cmd<<"/waypoint move "<<mark.pos.x<<' '<<mark.pos.y<<' '<<mark.pos.z<<' '<<std::quoted(mark.name);
        else if(key(GLFW_KEY_F4))cmd<<"/waypoint group "<<std::quoted(mark.group)<<' '<<std::quoted(mark.name);
        else cmd<<"/waypoint symbol "<<std::quoted(mark.symbol.empty()?"?":mark.symbol)<<' '<<std::quoted(mark.name);
        m_chat_input=cmd.str();
    }
}

void Game::handle_gameplay_input() {
    if (m_input_ptr->is_key_pressed(GLFW_KEY_F8) || m_input_ptr->is_key_pressed(GLFW_KEY_U)) {
        m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);
        m_minimap.panel=m_input_ptr->is_key_pressed(GLFW_KEY_F8)?Minimap::Panel::Settings:Minimap::Panel::Waypoints;
        m_minimap.selection=0;set_gameplay_input_active(false);return;
    }
    if (m_input_ptr->is_key_pressed(GLFW_KEY_G)) m_minimap.grid=!m_minimap.grid;
    if (m_input_ptr->is_key_pressed(GLFW_KEY_P)) m_minimap.circle=!m_minimap.circle;
    if (m_input_ptr->is_key_pressed(GLFW_KEY_L)) m_minimap.world_labels=!m_minimap.world_labels;
    if (m_input_ptr->is_key_pressed(GLFW_KEY_M)) m_minimap.enabled=!m_minimap.enabled;
    if (m_input_ptr->is_key_pressed(GLFW_KEY_I)) m_minimap.zoom=std::max(0,m_minimap.zoom-1);
    if (m_input_ptr->is_key_pressed(GLFW_KEY_O)) m_minimap.zoom=std::min(2,m_minimap.zoom+1);
    if (m_input_ptr->is_key_pressed(GLFW_KEY_Z)) m_minimap.enlarged=!m_minimap.enlarged;
    if (m_input_ptr->is_key_pressed(GLFW_KEY_Y)) m_minimap.rotating=!m_minimap.rotating;
    if (m_input_ptr->is_key_pressed(GLFW_KEY_K)) m_minimap.radar=!m_minimap.radar;
    if (m_input_ptr->is_key_pressed(GLFW_KEY_N)) m_minimap.mode=static_cast<Minimap::Mode>((static_cast<int>(m_minimap.mode)+1)%3);
    
    if (m_input_ptr->is_key_pressed(GLFW_KEY_B)) {m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);m_minimap.add_waypoint(m_player_ptr->get_position());}
    if (m_input_ptr->is_key_pressed(GLFW_KEY_J)) {m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);m_minimap.remove_nearest(m_player_ptr->get_position());}

    if (m_input_ptr->is_key_pressed(GLFW_KEY_F1) && !m_mobs.is_riding()) {
        cycle_game_mode();
    }

    if (m_input_ptr->is_key_pressed(GLFW_KEY_F3)) {
        m_show_debug_hud = !m_show_debug_hud;
    }

    // F4 — расширенный отладочный блок, работает только при открытом F3.
    if (m_show_debug_hud && m_input_ptr->is_key_pressed(GLFW_KEY_F4)) {
        m_show_debug_extended = !m_show_debug_extended;
    }

    // F10 — только в debug-режиме (F3), по требованию: не хотим, чтобы обычный игрок
    // случайно перематывал время суток нажатием функциональной клавиши. 1 нажатие = 1 минута
    // игрового времени; при цикле в 20 минут 10 нажатий переводят день в ночь и наоборот.
    if (m_show_debug_hud && m_input_ptr->is_key_pressed(GLFW_KEY_F10)) {
        m_day_night_cycle.advance(60.0f);
    }

    if (m_input_ptr->is_key_pressed(GLFW_KEY_LEFT_BRACKET)) {
        m_inventory_ptr->select_previous();
    }
    if (m_input_ptr->is_key_pressed(GLFW_KEY_RIGHT_BRACKET)) {
        m_inventory_ptr->select_next();
    }
    const float scroll = m_input_ptr->get_scroll_delta();
    if (scroll > 0.5f) m_inventory_ptr->select_previous();
    else if (scroll < -0.5f) m_inventory_ptr->select_next();
    for (int key = GLFW_KEY_1; key <= GLFW_KEY_9; ++key) {
        if (m_input_ptr->is_key_pressed(key)) {
            m_inventory_ptr->select_index(static_cast<size_t>(key - GLFW_KEY_1));
            break;
        }
    }

    auto mouse_delta = m_input_ptr->get_mouse_delta();
    m_camera_ptr->rotate(mouse_delta.x, mouse_delta.y);
    m_input_ptr->reset_mouse_delta();

    auto move_input = m_input_ptr->get_movement_input();
    if(m_mobs.riding_slime() && m_input_ptr->is_key_pressed(GLFW_KEY_F)){
        auto cargo=m_mobs.ridden_cargo();
        if(cargo&&!cargo->slots.empty()){
            m_carrier_cargo=std::move(cargo);m_container_session.open(*m_carrier_cargo);m_open_container_paired=nullptr;
            m_mobs.clear_ride_input();m_block_interaction_ptr->cancel_actions();
            m_audio.play(Audio::Sound::Chest,{},.65f,2,true);set_gameplay_input_active(false);return;
        }
        push_chat_message("Attach a chest with right click first.");
    }
    if (m_mobs.is_riding()) {
        // Верхом WASD/пробел/Ctrl управляют лошадью, а не игроком: руль — к направлению взгляда
        // (S не рулит, только тормозит/сдаёт назад), ПРОБЕЛ — прыжок, CTRL — ручник (дрифт), SHIFT — слезть.
        glm::vec3 front = m_camera_ptr->get_front();
        glm::vec3 right = m_camera_ptr->get_right();
        front.y = 0.0f;
        right.y = 0.0f;
        if (glm::length(front) > 0.001f) front = glm::normalize(front);
        if (glm::length(right) > 0.001f) right = glm::normalize(right);

        glm::vec3 wish = front * (m_mobs.riding_slime()?move_input.forward:std::max(move_input.forward, 0.0f)) + right * move_input.strafe;
        if (glm::length(wish) > 0.001f) wish = glm::normalize(wish);

        Horse_Ride_Input ride;
        ride.wish_dir = wish;
        ride.throttle = move_input.forward;
        ride.vertical = m_mobs.riding_slime() ? float(m_input_ptr->is_key_held(GLFW_KEY_SPACE))-float(m_input_ptr->is_key_held(GLFW_KEY_LEFT_CONTROL)) : 0.f;
        ride.jump = m_input_ptr->is_key_pressed(GLFW_KEY_SPACE);
        // Ручник (дрифт) — левый Ctrl, пробел — прыжок.
        // Ctrl: короткий клик — переключает бег, удержание дольше порога — ручник (дрифт).
        const bool ctrl_held = m_input_ptr->is_key_held(GLFW_KEY_LEFT_CONTROL);
        if (ctrl_held) m_ctrl_hold_time += m_delta_time;
        if (!ctrl_held && m_ctrl_was_held && m_ctrl_hold_time < Config::horse_sprint_tap_max_seconds) {
            ride.sprint_toggle = true;
        }
        if (!ctrl_held) m_ctrl_hold_time = 0.0f;
        m_ctrl_was_held = ctrl_held;
        ride.handbrake = ctrl_held && m_ctrl_hold_time >= Config::horse_drift_hold_seconds;
        m_mobs.set_ride_input(ride);
        if (m_input_ptr->is_key_pressed(GLFW_KEY_LEFT_SHIFT)) m_mobs.request_dismount();

        m_player_ptr->set_movement_input({0.0f, 0.0f, false, false}, m_camera_ptr->get_front(), m_camera_ptr->get_right());
        return;
    }

    m_ctrl_was_held = false;
    m_ctrl_hold_time = 0.0f;

    m_mobs.clear_ride_input();
    m_player_ptr->set_movement_input(move_input, m_camera_ptr->get_front(), m_camera_ptr->get_right());
}

void Game::set_gameplay_input_active(bool active) {
    m_window_ptr->set_cursor_mode(active ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    m_input_ptr->reset_mouse_tracking();
}

namespace {
// infinite_stack — Creative: там стак хранится как {блок, count = 0} («запас бесконечен», см.
// Inventory::get_hotbar_slot / get_panel_slot), и Item_Stack::is_empty() (count <= 0) принимал
// ВСЕ такие слоты за пустые — иконки блоков в инвентаре и хотбаре Creative просто не рисовались.
Hud_Inventory_Slot make_hud_slot(const Item_Stack& stack, bool infinite_stack = false) {
    const bool empty = stack.type == Block_Types::Air || (!infinite_stack && stack.count <= 0);
    if (empty) {
        return {glm::vec4(0.0f), "", 0, true};
    }
    const Block_Properties& props = get_block_props(stack.type);
    // Иконка — верхняя грань блока (для большинства блоков она же самая узнаваемая).
    // UV уже предрасчитан Block_Registry при загрузке blocks.json — атлас тут
    // спрашивать по индексу больше не нужно, просто читаем готовый прямоугольник.
    float durability = -1.0f;
    const int max_durability = effective_max_durability(stack);
    if (max_durability > 0 && stack.damage > 0) {
        durability = 1.0f - static_cast<float>(stack.damage) / static_cast<float>(max_durability);
    }
    std::string display_name=stack.custom_name.empty()?props.name:stack.custom_name;
    const int enchant_count=stack.enchant_durability+stack.enchant_efficiency+stack.enchant_fortune+
        stack.enchant_sharpness+stack.enchant_protection+stack.enchant_looting+stack.enchant_feather_falling;
    if (enchant_count>0) {
        display_name += " [";
        if (stack.enchant_durability) display_name += " U"+std::to_string(stack.enchant_durability);
        if (stack.enchant_efficiency) display_name += " E"+std::to_string(stack.enchant_efficiency);
        if (stack.enchant_fortune) display_name += " F"+std::to_string(stack.enchant_fortune);
        if (stack.enchant_sharpness) display_name += " S"+std::to_string(stack.enchant_sharpness);
        if (stack.enchant_protection) display_name += " P"+std::to_string(stack.enchant_protection);
        if (stack.enchant_looting) display_name += " L"+std::to_string(stack.enchant_looting);
        if (stack.enchant_feather_falling) display_name += " FF"+std::to_string(stack.enchant_feather_falling);
        display_name += " ]";
    }
    Hud_Inventory_Slot slot{props.uv_icon, display_name, stack.count, false, durability};
    slot.enchanted = enchant_count > 0;
    // В превью повторяем не только материал, но и базовую форму блока.
    // Иначе shaped-блоки (например, ступеньки) ошибочно выглядели обычными кубами.
    if (!props.is_item && props.mesh_style == Block_Mesh_Style::Block) {
        slot.as_stairs = props.shape == Block_Shape::Stairs;
        slot.as_slab = props.shape == Block_Shape::Slab;
        slot.as_cube = props.shape == Block_Shape::None;
        // Instead of displaying their upper texture as a flat sprite, draw their real silhouette.
        switch (props.shape) {
            case Block_Shape::Door:
            case Block_Shape::Trapdoor:
            case Block_Shape::PressurePlate:
            case Block_Shape::Button:
            case Block_Shape::Bed:
            case Block_Shape::TorchPost:
            case Block_Shape::LeverPost:
                slot.icon_shape = props.shape;
                break;
            default: break;
        }
        slot.uv_cube_top = props.textures.top;
        slot.uv_cube_left = props.textures.has_front ? props.textures.front : props.textures.side;
        slot.uv_cube_right = props.textures.side;
        slot.uv_cube_bottom = props.textures.bottom;
    }
    return slot;
}
} // namespace

// ============================================================================
//  Настройки (options.txt) и миры (worlds/<папка>/world.json)
// ============================================================================
namespace {
    namespace fs = std::filesystem;
    constexpr const char* k_worlds_root = "worlds";
    constexpr const char* k_options_path = "options.txt";

    std::string now_string() {
        const std::time_t t = std::time(nullptr);
        std::tm tm_buf{};
#ifdef _WIN32
        localtime_s(&tm_buf, &t);
#else
        localtime_r(&t, &tm_buf);
#endif
        char buffer[32];
        std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &tm_buf);
        return buffer;
    }

    std::string sanitize_dir_name(const std::string& name) {
        std::string out;
        for (const char c : name) {
            const unsigned char u = static_cast<unsigned char>(c);
            if (std::isalnum(u) || c == '_' || c == '-') out += static_cast<char>(std::tolower(u));
            else if (c == ' ' && !out.empty() && out.back() != '_') out += '_';
        }
        while (!out.empty() && out.back() == '_') out.pop_back();
        return out.empty() ? "world" : out;
    }

    std::string unique_dir_name(const std::string& base) {
        std::error_code ec;
        std::string candidate = base;
        for (int i = 2; fs::exists(fs::path(k_worlds_root) / candidate, ec); ++i) {
            candidate = base + "_" + std::to_string(i);
        }
        return candidate;
    }

    std::uint32_t seed_from_text(const std::string& text) {
        if (text.empty()) {
            std::random_device rd;
            return rd() & 0x7fffffffu;
        }
        bool numeric = text.size() <= 9;
        for (const char c : text) if (!std::isdigit(static_cast<unsigned char>(c))) numeric = false;
        if (numeric) return static_cast<std::uint32_t>(std::stoul(text));
        std::uint32_t h = 0; // как String.hashCode в Java: одинаковый текст — одинаковый мир
        for (const char c : text) h = h * 31u + static_cast<unsigned char>(c);
        return h & 0x7fffffffu;
    }

    std::string trim(const std::string& s) {
        size_t a = 0, b = s.size();
        while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
        return s.substr(a, b - a);
    }
}

void Game::load_options() {
    std::ifstream file(k_options_path);
    std::string line;
    bool found_visual_distance = false;
    while (std::getline(file, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        try {
            if (key == "audio_volume") m_audio.setVolume(std::stof(value));
            else if (key == "gui_scale") m_gui_scale_setting = std::clamp(std::stoi(value), 0, 4);
            else if (key == "mouse_sensitivity") m_input_ptr->set_mouse_sensitivity(std::clamp(std::stof(value), 0.05f, 1.0f));
            else if (key == "difficulty") m_difficulty = std::clamp(std::stoi(value), 0, 2);
            else if (key == "render_distance") m_render_distance = Visual_Render_Distance::clamp(std::stoi(value));
            else if (key == "visual_render_distance") {
                m_visual_render_distance = Visual_Render_Distance::clamp(std::stoi(value));
                found_visual_distance = true;
            }
            else if (key == "flora_distance") m_flora_distance = std::clamp(std::stoi(value), 2, Config::flora_render_distance_max);
            else if (key == "vertical_distance") {
                // 0 — авто; иначе не меньше минимума (значение 1 из старых файлов даёт минимум).
                const int v = std::stoi(value);
                m_vertical_distance_setting = v <= 0 ? 0 : std::clamp(v, Config::vertical_render_min, Config::vertical_render_max);
            }
            else if (key == "chunk_fade") m_chunk_fade_seconds = std::clamp(std::stof(value), Config::chunk_fade_seconds_min, Config::chunk_fade_seconds_max);
            else if (key == "antialiasing") m_aa_mode = std::clamp(std::stoi(value), 0, Config::antialiasing_mode_count - 1);
            else if (key == "film_grain") m_film_grain = std::clamp(std::stof(value), 0.0f, 1.0f);
            else if (key == "vignette") m_vignette_level = std::clamp(std::stoi(value), 0, Config::vignette_level_count - 1);
            else if (key == "meshlet_renderer") m_meshlet_renderer_enabled = std::stoi(value) != 0;
            else if (key == "gpu_backend_mode") m_gpu_backend_mode = std::clamp(std::stoi(value), -1, 1);
            else if (key == "minimap_enabled") m_minimap.enabled=std::stoi(value)!=0;
            else if (key == "minimap_zoom") m_minimap.zoom=std::clamp(std::stoi(value),0,2);
            else if (key == "minimap_rotation") m_minimap.rotating=std::stoi(value)!=0;
            else if (key == "minimap_circle") m_minimap.circle=std::stoi(value)!=0;
            else if (key == "minimap_grid") m_minimap.grid=std::stoi(value)!=0;
            else if (key == "minimap_radar") m_minimap.radar=std::stoi(value)!=0;
            else if (key == "minimap_labels") m_minimap.world_labels=std::stoi(value)!=0;
            else if (key == "minimap_mode") m_minimap.mode=static_cast<Minimap::Mode>(std::clamp(std::stoi(value),0,2));
            else if (key.starts_with("minimap_")) m_minimap.set_option(key.substr(8),value);
            else if (key == "language") Localization::get().set_language(value);
        } catch (...) {}
    }
    // Older options.txt files have only render_distance; preserve their prior
    // visibility on upgrade rather than silently expanding the world window.
    m_migrate_legacy_visual_distance = !found_visual_distance;
    if (!found_visual_distance) m_visual_render_distance = m_render_distance;
    m_visual_render_distance = Visual_Render_Distance::visual(m_render_distance, m_visual_render_distance);
    Hud::set_gui_scale_setting(m_gui_scale_setting);
    m_renderer_ptr->set_gpu_compatibility_mode(m_gpu_backend_mode < 0
        ? m_renderer_ptr->is_gpu_compatibility_recommended() : m_gpu_backend_mode == 1);
    m_renderer_ptr->set_flora_render_distance(m_flora_distance);
    m_renderer_ptr->set_render_distance(m_render_distance);
    m_renderer_ptr->set_meshlet_renderer_enabled(m_meshlet_renderer_enabled);
    m_meshlet_renderer_enabled = m_renderer_ptr->is_meshlet_renderer_enabled();
    OC_PLOT("Meshlet renderer enabled", m_meshlet_renderer_enabled ? 1 : 0);
    apply_graphics_settings();
}

void Game::save_options() const {
    std::ofstream file(k_options_path, std::ios::trunc);
    if (!file) return;
    file << "audio_volume=" << m_audio.volume() << "\n"
         << "gui_scale=" << m_gui_scale_setting << "\n"
         << "mouse_sensitivity=" << m_input_ptr->get_mouse_sensitivity() << "\n"
         << "difficulty=" << m_difficulty << "\n"
         << "render_distance=" << m_render_distance << "\n"
         << "visual_render_distance=" << m_visual_render_distance << "\n"
         << "flora_distance=" << m_flora_distance << "\n"
         << "vertical_distance=" << m_vertical_distance_setting << "\n"
         << "chunk_fade=" << m_chunk_fade_seconds << "\n"
         << "antialiasing=" << m_aa_mode << "\n"
         << "film_grain=" << m_film_grain << "\n"
         << "vignette=" << m_vignette_level << "\n"
         << "meshlet_renderer=" << (get_meshlet_renderer_enabled() ? 1 : 0) << "\n"
         << "gpu_backend_mode=" << m_gpu_backend_mode << "\n"
         << "language=" << Localization::get().get_language() << "\n";
    m_minimap.write_options(file);
}

int Game::get_effective_vertical_distance() const {
    if (m_vertical_distance_setting > 0) return m_vertical_distance_setting;
    return Config::auto_vertical_render_distance(get_effective_visual_distance());
}

void Game::apply_vertical_distance() {
    if (m_chunk_manager_ptr) m_chunk_manager_ptr->set_vertical_radius(get_effective_vertical_distance());
}

void Game::apply_graphics_settings() {
    if (m_renderer_ptr) {
        m_renderer_ptr->set_chunk_fade_seconds(m_chunk_fade_seconds);
        m_renderer_ptr->set_post_processing(m_aa_mode, m_film_grain);
    }
    if (m_hud_ptr) {
        const float strengths[Config::vignette_level_count] = {0.0f, 0.15f, 0.3f, 0.5f};
        m_hud_ptr->set_vignette_strength(strengths[std::clamp(m_vignette_level, 0, Config::vignette_level_count - 1)]);
    }
    apply_vertical_distance();
}

void Game::set_vertical_distance_setting(int value) {
    m_vertical_distance_setting = value <= 0 ? 0 : std::clamp(value, Config::vertical_render_min, Config::vertical_render_max);
    apply_vertical_distance();
}

void Game::set_chunk_fade_seconds(float seconds) {
    m_chunk_fade_seconds = std::clamp(seconds, Config::chunk_fade_seconds_min, Config::chunk_fade_seconds_max);
    if (m_renderer_ptr) m_renderer_ptr->set_chunk_fade_seconds(m_chunk_fade_seconds);
}

void Game::set_aa_mode(int mode) {
    m_aa_mode = std::clamp(mode, 0, Config::antialiasing_mode_count - 1);
    if (m_renderer_ptr) m_renderer_ptr->set_post_processing(m_aa_mode, m_film_grain);
}

void Game::set_film_grain(float value) {
    m_film_grain = std::clamp(value, 0.0f, 1.0f);
    if (m_renderer_ptr) m_renderer_ptr->set_post_processing(m_aa_mode, m_film_grain);
}

void Game::set_vignette_level(int level) {
    m_vignette_level = std::clamp(level, 0, Config::vignette_level_count - 1);
    apply_graphics_settings();
}

bool Game::is_vulkan_renderer() const {
    return m_window_ptr && m_window_ptr->is_vulkan();
}

bool Game::is_meshlet_renderer_available() const {
    return m_renderer_ptr && m_renderer_ptr->is_meshlet_renderer_available();
}

void Game::set_gpu_backend_mode(int mode) {
    m_gpu_backend_mode = std::clamp(mode, -1, 1);
    if (m_renderer_ptr) {
        const bool compatibility = m_gpu_backend_mode < 0
            ? m_renderer_ptr->is_gpu_compatibility_recommended() : m_gpu_backend_mode == 1;
        m_renderer_ptr->set_gpu_compatibility_mode(compatibility);
        m_meshlet_renderer_enabled = m_renderer_ptr->is_meshlet_renderer_enabled();
    }
    save_options();
}

void Game::set_meshlet_renderer_enabled(bool enabled) {
    if (!m_renderer_ptr || !m_renderer_ptr->is_meshlet_renderer_available()) {
        m_meshlet_renderer_enabled = false;
    } else {
        m_renderer_ptr->set_meshlet_renderer_enabled(enabled);
        m_meshlet_renderer_enabled = m_renderer_ptr->is_meshlet_renderer_enabled();
    }
    OC_PLOT("Meshlet renderer enabled", m_meshlet_renderer_enabled ? 1 : 0);
    save_options();
}

bool Game::is_gpu_visual_render_available() const {
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    // Allow configuring the value in the main menu before any world exists.
    // Once a world exists, disable the slider when GPU-owned generation was
    // rejected by the current device (otherwise extra distance burns CPU).
    return is_vulkan_renderer() && (!m_chunk_manager_ptr ||
        (m_vulkan_game_mirror && m_vulkan_game_mirror->ownedCapacity() > 0));
#else
    return false;
#endif
}

int Game::get_effective_visual_distance() const {
    return Visual_Render_Distance::effective(m_render_distance,m_visual_render_distance,
                                             is_gpu_visual_render_available());
}

void Game::apply_render_distances() {
    if (m_migrate_legacy_visual_distance && m_chunk_manager_ptr) {
        // Legacy Vulkan used render_distance for the whole GPU window, with a
        // six-chunk CPU near zone. Only migrate when GPU-owned world is active.
        m_render_distance = Visual_Render_Distance::migrate_legacy_ordinary(
            m_render_distance, is_gpu_visual_render_available());
        m_migrate_legacy_visual_distance = false;
    }
    const int visual = get_effective_visual_distance();
    if (m_chunk_manager_ptr) {
        m_chunk_manager_ptr->set_gpu_generation_cpu_radius(m_render_distance);
        m_chunk_manager_ptr->set_load_radius(visual);
    }
    if (m_renderer_ptr) m_renderer_ptr->set_render_distance(visual);
    if (m_camera_ptr) {
        // A square X/Z window has a diagonal longer than its side radius.
        // The old fixed 1000-block far plane silently clipped visual=48.
        m_camera_ptr->set_far_clip(Visual_Render_Distance::projection_far(visual));
    }
    apply_vertical_distance();
}

void Game::set_render_distance(int chunks) {
    m_migrate_legacy_visual_distance = false; // explicit user selection
    m_render_distance = Visual_Render_Distance::clamp(chunks);
    // Raising the CPU radius must never put it outside the visual window.
    m_visual_render_distance = Visual_Render_Distance::visual(m_render_distance, m_visual_render_distance);
    apply_render_distances();
}

void Game::set_visual_render_distance(int chunks) {
    m_migrate_legacy_visual_distance = false;
    m_visual_render_distance = Visual_Render_Distance::visual(m_render_distance, chunks);
    apply_render_distances();
}

void Game::set_flora_distance(int chunks) {
    m_flora_distance = std::clamp(chunks, 2, Config::flora_render_distance_max);
    if (m_renderer_ptr) m_renderer_ptr->set_flora_render_distance(m_flora_distance);
}

void Game::set_mouse_sensitivity(float value) {
    m_input_ptr->set_mouse_sensitivity(std::clamp(value, 0.05f, 1.0f));
}

void Game::cycle_language() {
    Localization& loc = Localization::get();
    const std::vector<std::string>& languages = loc.get_available_languages();
    if (languages.empty()) return;
    const auto it = std::find(languages.begin(), languages.end(), loc.get_language());
    const size_t next = it == languages.end() ? 0 : (static_cast<size_t>(it - languages.begin()) + 1) % languages.size();
    loc.set_language(languages[next]);
}

void Game::set_gui_scale_setting(int value) {
    m_gui_scale_setting = std::clamp(value, 0, 4);
    Hud::set_gui_scale_setting(m_gui_scale_setting);
}

std::vector<Game::World_Info> Game::list_worlds() const {
    struct Item { World_Info info; std::string played; };
    std::vector<Item> items;
    std::error_code ec;
    if (!fs::exists(k_worlds_root, ec)) return {};
    for (const auto& entry : fs::directory_iterator(k_worlds_root, ec)) {
        if (!entry.is_directory()) continue;
        const std::string dir = entry.path().filename().string();
        World_File file(entry.path() / "world.json");
        World_Settings st;
        if (!file.load(st)) continue;
        Item item;
        item.info.dir = dir;
        item.info.name = st.name;
        item.info.detail = st.name + " (" + dir + (st.last_played.empty() ? "" : ", " + st.last_played) + ")";
        item.info.detail2 = tr("worlds.detail", {tr(st.game_mode == "survival" ? "mode.survival" : "mode.creative"),
                                                 st.generation_folder, std::to_string(st.seed)});
        item.played = st.last_played;
        items.push_back(std::move(item));
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        if (a.played != b.played) return a.played > b.played;   // свежие сверху
        return a.info.dir < b.info.dir;
    });
    std::vector<World_Info> out;
    out.reserve(items.size());
    for (Item& item : items) out.push_back(std::move(item.info));
    return out;
}

bool Game::create_world(const std::string& name, const std::string& seed_text, Game_Mode mode,
                        const std::string& generation_folder, const std::string& dimension,
                        const std::string& biome, std::string& error) {
    std::string clean = trim(name);
    if (clean.empty()) clean = tr("create.world_name_default");

    World_Settings st;
    st.name = clean;
    st.generation_folder = generation_folder;
    if (!find_dimension_info(dimension)) { error = "Unknown dimension: " + dimension; return false; }
    st.dimension = dimension;
    st.biome = biome;
    st.seed = seed_from_text(trim(seed_text));
    st.generation_algorithm = 4; // shared binary32 OpenSimplex2S material contract
    st.game_mode = mode == Game_Mode::Survival ? "survival" : "creative";
    st.last_played = now_string();

    const std::string dir = unique_dir_name(sanitize_dir_name(clean));
    World_File file(fs::path(k_worlds_root) / dir / "world.json");
    if (!file.save(st)) {
        error = "Cannot write world files";
        return false;
    }
    return load_world(dir);
}

void Game::teardown_world() {
    reset_audio_world();
    m_minimap.reset();m_minimap_entities.clear();
    m_vulkan_chunk_feed.clear();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_vulkan_game_mirror->detachWorld();
#endif
    if (m_mobs.is_riding()) apply_mob_result(m_mobs.dismount(false, mob_view(), Mob_Blocked_Fn()));
    if (is_container_open()) close_container();
    m_chat_open = false;
    m_chat_input.clear();
    // Pending portals belong to the world being closed, never to the next save.
    m_pending_portal_type.clear();
    m_pending_command_portal_type.clear();
    m_dimension_landing = false;
    m_portal_contact_time = 0.f;
    m_portal_cooldown = 0.f;
    m_portal_exit_lock = false;
    m_destination_site_to_validate.reset();
    m_pending_portal_delay = 0.f;
    m_fire.clear();
    m_tnt.clear();
    m_falling_blocks.clear();
    m_portal_links.clear();
    m_mobs.clear();
    m_villages.clear();
    m_crops_ptr.reset();
    m_saplings_ptr.reset();
    m_iso_capture_ptr.reset(); // до Chunk_Manager: снимок держит на него ссылку
    if (m_chunk_manager_ptr) {
        m_chunk_manager_ptr->clear(); // сохраняет изменённые чанки
        for (const glm::ivec3& position : m_chunk_manager_ptr->take_unloaded_chunk_positions()) {
            m_renderer_ptr->invalidate_chunk_cache(position);
        m_vulkan_chunk_feed.chunkUnloaded({(m_world_generator?static_cast<int32_t>(m_world_generator->get_dimension_id()):0), position.x, position.y, position.z});
        }
        m_chunk_manager_ptr.reset();
    }
    m_block_interaction_ptr.reset();
    m_world_generator.reset();
    m_dropped_items_ptr.reset();
    m_inventory_ptr.reset();
    m_player_ptr.reset();
}

void Game::save_world(bool flush_chunks) {
    if (!m_chunk_manager_ptr || !m_player_ptr) return;
    m_world_settings.generation_folder = m_generation_folder;
    m_world_settings.game_mode = m_game_mode == Game_Mode::Survival ? "survival" : (m_spectator ? "spectator" : "creative");
    m_world_settings.last_played = now_string();
    const glm::vec3 p = m_player_ptr->get_position();
    m_world_settings.has_player_position = true;
    m_world_settings.player_x = p.x;
    m_world_settings.player_y = p.y;
    m_world_settings.player_z = p.z;
    m_world_settings.player_effects=m_player_ptr->effects().serialize();
    m_dimension_positions[m_world_settings.dimension] = p;
    save_dimension_positions();
    {
        std::ofstream portals(m_world_file.get_path().parent_path() / "portal_sites.txt", std::ios::trunc);
        if (portals) m_portal_links.save(portals);
        std::ofstream fires(dimension_data_file("fires"), std::ios::trunc);
        if (fires) m_fire.save(fires);
    }
    // Замороженное (Fixed) время не пишем: оно не принадлежит миру и не должно затирать сохранённое.
    if (!m_day_night_cycle.is_frozen()) {
        m_world_settings.day_time = m_day_night_cycle.get_normalized_time();
        m_world_settings.day_count = m_day_night_cycle.get_day_count();
    }
    if(m_carrier_cargo)close_container();
        {const auto pet_path=dimension_data_file("pets");auto pet_temp=pet_path;pet_temp+=".tmp";
            std::ofstream pets(pet_temp,std::ios::trunc);if(pets){m_mobs.save_pets(pets);pets.flush();if(pets){pets.close();std::error_code ec;std::filesystem::rename(pet_temp,pet_path,ec);if(ec)LOG_ERROR("Pet save rename: "+ec.message());}}}
    {const auto path=dimension_data_file("bosses");auto temp=path;temp+=".tmp";
        std::ofstream out(temp,std::ios::trunc);if(out){m_mobs.save_bosses(out);out.flush();out.close();
            if(out){std::error_code ec;std::filesystem::rename(temp,path,ec);if(ec)LOG_ERROR("Boss save rename: "+ec.message());}}}
    {const auto path=dimension_data_file("wild_mobs");auto temp=path;temp+=".tmp";
        std::ofstream wild(temp,std::ios::trunc);
        if(wild){m_mobs.save_wild(wild);wild.flush();wild.close();if(wild){std::error_code ec;std::filesystem::rename(temp,path,ec);if(ec)LOG_ERROR("Wild mob save rename: "+ec.message());}else LOG_ERROR("Wild mob save write failed");}
        else LOG_ERROR("Wild mob save open failed");}
    if (m_world_settings.dimension == "overworld") {
        const auto path=dimension_data_file("carriers");auto temp=path;temp+=".tmp";
        {std::ofstream carriers(temp,std::ios::trunc);if(carriers){m_mobs.save_carriers(carriers);carriers.flush();if(carriers){carriers.close();std::error_code ec;std::filesystem::rename(temp,path,ec);if(ec)LOG_ERROR("Carrier save rename: "+ec.message());}}}
        std::ofstream citizens(dimension_data_file("villagers"),std::ios::trunc);
        if(citizens) citizens << m_villages.serialize();
    }
    m_world_file.save(m_world_settings);
    if (flush_chunks) {
        m_chunk_manager_ptr->save_all();
        // Save timers only after the chunk/block-entity flush. The lightweight
        // position-only save after dimension landing must not overwrite them.
        const auto path=dimension_data_file("copper_logic");auto temp=path;temp+=".tmp";
        std::ofstream out(temp,std::ios::trunc);
        if(out){m_logic.save(out);out.flush();out.close();
            if(out){std::error_code ec;std::filesystem::rename(temp,path,ec);if(ec)LOG_ERROR("Copper Logic save rename: "+ec.message());}
            else LOG_ERROR("Copper Logic snapshot write failed");}
        else LOG_ERROR("Copper Logic snapshot open failed");
    }
    if (m_inventory_ptr) {
        m_inventory_ptr->drop_carried_into_inventory(); // курсор и сетка крафта возвращаются в сумку
        std::ofstream inv(m_world_file.get_path().parent_path() / "inventory.txt", std::ios::trunc);
        if (inv) inv << m_inventory_ptr->serialize();
    }
    if (m_crops_ptr) {
        std::ofstream crops(dimension_data_file("crops"), std::ios::trunc);
        if (crops) crops << m_crops_ptr->serialize();
    }
    if (m_saplings_ptr) {
        std::ofstream saplings(dimension_data_file("saplings"), std::ios::trunc);
        if (saplings) saplings << m_saplings_ptr->serialize();
    }
}

void Game::close_world() {
    if (!is_world_loaded()) return;
    save_world();
    teardown_world();
    m_world_dir.clear();
}

bool Game::delete_world(const std::string& dir) {
    if (dir.empty() || dir == m_world_dir) return false;
    std::error_code ec;
    const fs::path path = fs::path(k_worlds_root) / dir;
    if (!fs::exists(path, ec)) return false;
    Region_File::forget_under(path);
    fs::remove_all(path, ec);
    return !ec;
}

bool Game::load_world(const std::string& dir) {
    OC_ZONE("Game::load_world");
    if (is_world_loaded()) close_world();

    World_File file(fs::path(k_worlds_root) / dir / "world.json");
    World_Settings st;
    if (!file.load(st)) {
        LOG_ERROR("Cannot load world: " + dir);
        return false;
    }
    if (!find_dimension_info(st.dimension)) {
        LOG_ERROR("Missing dimension definition: " + st.dimension);
        return false;
    }
    m_world_dir = dir;
    m_world_file = file;
    m_world_settings = st;
    load_dimension_positions();
    m_generation_folder = st.generation_folder;
    m_game_mode = st.game_mode == "survival" ? Game_Mode::Survival : Game_Mode::Creative;
    m_spectator = st.game_mode == "spectator";

    glm::vec3 saved(st.player_x, st.player_y, st.player_z);
    setup_world_objects(st.has_player_position ? &saved : nullptr);
    m_loading_world = true;
    LOG_INFO("Loaded world \"" + st.name + "\" from " + file.get_path().string());
    return true;
}

void Game::setup_world_objects(const glm::vec3* saved_position) {
    m_chunk_manager_ptr = std::make_unique<Chunk_Manager>(m_render_distance);
    m_chunk_manager_ptr->set_block_change_listener([this](glm::ivec3 p){
        // Снимок состояния источника нужен для кратких NC-фронтов.
        m_logic.notify_block_changed(p,
            m_chunk_manager_ptr->get_block_world(p.x,p.y,p.z),
            m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z));
    });
    m_chunk_manager_ptr->set_gpu_generation_cpu_radius(m_render_distance);
    m_chunk_manager_ptr->set_vulkan_primary(m_window_ptr->is_vulkan());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_chunk_manager_ptr->set_vulkan_worldgen(&m_vulkan_game_mirror->worldgenRuntime());
#endif
    apply_vertical_distance();
    m_world_generator = std::make_unique<World_Generator>(m_generation_folder, m_world_settings.seed,
                                                        dimension_from_name(m_world_settings.dimension));
    m_world_generator->set_biome(biome_from_name(m_world_settings.biome));
    m_world_generator->set_generation_algorithm(m_world_settings.generation_algorithm);
    m_mobs.set_biome_lookup([this](int x, int y, int z) { return m_world_generator->get_biome_name(x, y, z); });
    m_block_interaction_ptr = std::make_unique<Block_Interaction>();
    m_crops_ptr = std::make_unique<Crop_Manager>();
    m_block_interaction_ptr->set_crop_manager(m_crops_ptr.get());
    {
        std::ifstream crops(dimension_data_file("crops"));
        if (crops) {
            const std::string text{std::istreambuf_iterator<char>(crops), std::istreambuf_iterator<char>()};
            m_crops_ptr->deserialize(text);
        }
    }
    load_dimension_fire();
    m_saplings_ptr = std::make_unique<Sapling_Manager>();
    m_block_interaction_ptr->set_sapling_manager(m_saplings_ptr.get());
    {
        std::ifstream saplings(dimension_data_file("saplings"));
        if (saplings) {
            const std::string text{std::istreambuf_iterator<char>(saplings), std::istreambuf_iterator<char>()};
            m_saplings_ptr->deserialize(text);
        }
    }

    m_player_ptr = std::make_unique<Player>();
    if(!m_world_settings.player_effects.empty()&&!m_player_ptr->effects().deserialize(m_world_settings.player_effects)) LOG_ERROR("Invalid player effect snapshot");
    m_inventory_ptr = std::make_unique<Inventory>();
    m_inventory_ptr->set_mode(m_game_mode);
    m_mobs.set_hostiles_enabled(true);
    {
        std::ifstream inv(m_world_file.get_path().parent_path() / "inventory.txt");
        if (inv) {
            const std::string text{std::istreambuf_iterator<char>(inv), std::istreambuf_iterator<char>()};
            m_inventory_ptr->deserialize(text);
        }
    }
    m_player_ptr->set_fall_damage_enabled(m_game_mode == Game_Mode::Survival);
    m_player_ptr->set_hunger_enabled(m_game_mode == Game_Mode::Survival);
    m_player_ptr->set_flying(m_spectator);
    m_player_ptr->set_double_jump_flight(m_game_mode == Game_Mode::Creative && !m_spectator);
    m_player_ptr->set_noclip(m_spectator);
    m_logic = Logic_Manager{};
    {std::ifstream logic(dimension_data_file("copper_logic"));
        if(logic&&!m_logic.load(logic))LOG_ERROR("Invalid Copper Logic snapshot; rebuilding from loaded blocks");}
    m_copper_visual_tick.reset();
    m_copper_wire_visual.clear();
    m_logic_scan_timer = 0;
    m_dropped_items_ptr = std::make_unique<Dropped_Item_Manager>();
    m_container_session = Container_Session{};
    m_open_container_paired = nullptr;
    m_enchant_seed = 0x5A19F37Bu;
    m_chat_log.clear();
    m_mobs.reset_timers();
    load_villagers();
    {std::ifstream pets(dimension_data_file("pets"));if(pets)m_mobs.load_pets(pets);}
    {std::ifstream wild(dimension_data_file("wild_mobs"));if(wild)m_mobs.load_wild(wild);}
    {std::ifstream bosses(dimension_data_file("bosses"));if(bosses)m_mobs.load_bosses(bosses);}
    if(m_world_settings.dimension=="overworld"){std::ifstream carriers(dimension_data_file("carriers"));if(carriers)m_mobs.load_carriers(carriers);}
    m_tick.reset();
    m_player_next_attack_tick = m_next_projectile_tick = 0;
    m_bow_charge=m_drink_progress=0.f;m_use_slot=-1;m_use_item=Block_Types::Air;
    m_input_ptr->latch_tick_input(false);
    m_jump_pending = false;
    // Цикл принадлежит измерению: там, где время не идёт (Fixed), оно заморожено на своей отметке,
    // иначе — идёт и восстанавливается из world.json.
    {
        const Dimension_Info& dim = get_dimension_info(dimension_from_name(m_world_settings.dimension));
        const bool fixed = dim.time_mode == Time_Mode::Fixed;
        m_day_night_cycle.set_frozen(fixed);
        m_day_night_cycle.set_normalized_time(fixed ? dim.fixed_time : m_world_settings.day_time);
        if (!fixed) m_day_night_cycle.set_day_count(m_world_settings.day_count);
    }

    // Точка появления: в обычных измерениях — колонка (8, 8); в мире без земли — ближайший остров.
    int spawn_x = 8;
    int spawn_z = 8;
    const int spawn_surface = m_world_generator->find_spawn_surface(spawn_x, spawn_z);
    m_spawn_position = glm::vec3(
        static_cast<float>(spawn_x),
        static_cast<float>(spawn_surface + 2),
        static_cast<float>(spawn_z));
    const glm::vec3 start = saved_position ? *saved_position : m_spawn_position;
    // Prepare the landing region before the chunk stream starts. The first visible column
    // must not be the one that pays for a cold cave + hydrology cache; subsequent regions
    // are prepared by Chunk_Manager's movement lookahead on background workers.
    m_world_generator->prewarm_generation_region_for_chunk(
        static_cast<int>(std::floor(start.x / static_cast<float>(Config::chunk_size))),
        static_cast<int>(std::floor(start.z / static_cast<float>(Config::chunk_size))));
    m_player_ptr->set_position(start);
    reset_player_interpolation();

    m_camera_ptr = std::make_unique<Camera>(
        start + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -30.0f);

    m_chunk_manager_ptr->set_world_generator(*m_world_generator);
    m_chunk_manager_ptr->set_texture_atlas(m_renderer_ptr->get_texture_atlas());
    m_chunk_manager_ptr->set_world_storage(m_world_file, m_world_generator->get_storage_key());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_vulkan_game_mirror->attachWorld(*m_chunk_manager_ptr);
#endif
    apply_render_distances();
    m_chunk_manager_ptr->update_player_position(start.x, start.y, start.z);
}

float Game::get_world_load_progress() const {
    if (!m_chunk_manager_ptr || !m_player_ptr) return 0.0f;
    const glm::vec3 p = m_player_ptr->get_position();
    const glm::ivec3 c = m_chunk_manager_ptr->get_chunk_coords_for_world(
        static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)), static_cast<int>(std::floor(p.z)));
    int have = 0;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz)
            for (int dy = -1; dy <= 1; ++dy)
                if (m_chunk_manager_ptr->get_chunk(c.x + dx, c.y + dy, c.z + dz)) ++have;
    return static_cast<float>(have) / 27.0f;
}

void Game::pump_world_loading() {
    if (!m_chunk_manager_ptr) return;
    // update_player_position() already collects completed chunk and mesh jobs. Calling the
    // collectors here as well doubled main-thread chunk insertion during the loading screen.
    const glm::vec3 p = m_player_ptr->get_position();
    m_chunk_manager_ptr->update_player_position(p.x, p.y, p.z);
}

// ============================================================================
//  Экраны и текстовый ввод
// ============================================================================
glm::vec2 Game::get_cursor_position() const {
    double x = 0.0, y = 0.0;
    glfwGetCursorPos(m_window_ptr->get_glfw_ptr(), &x, &y);
    return {static_cast<float>(x), static_cast<float>(y)};
}

glm::ivec2 Game::get_window_size() const {
    return {m_window_ptr->get_width(), m_window_ptr->get_height()};
}

bool Game::is_caret_visible() const {
    return std::fmod(static_cast<float>(glfwGetTime()), 1.0f) < 0.5f;
}

void Game::clear_menu_frame() {
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (m_vulkan_game_mirror) {
        m_vulkan_game_mirror->setMenuClear({Config::clear_color_r, Config::clear_color_g, Config::clear_color_b});
        return;
    }
#endif
    m_renderer_ptr->clear_screen(Config::clear_color_r, Config::clear_color_g, Config::clear_color_b);
}

void Game::render_hud_screen(const Hud_Screen& screen, int hovered,
                             const std::vector<Hud_World_Entry>* worlds,
                             int selected_world, float scroll_px) {
    if (screen.dirt_background) clear_menu_frame();
    m_hud_ptr->draw_menu_screen(m_window_ptr->get_width(), m_window_ptr->get_height(), screen, hovered,
                                worlds, selected_world, scroll_px, is_caret_visible());
}

void Game::render_loading_screen(const std::string& title, const std::string& status, float progress) {
    clear_menu_frame();
    m_hud_ptr->draw_loading_screen(m_window_ptr->get_width(), m_window_ptr->get_height(), title, status, progress);
}

std::string* Game::active_text_target() {
    if (m_chat_open) return &m_chat_input;
    return m_text_target;
}

void Game::begin_text_input(std::string* target, size_t max_length) {
    m_text_target = target;
    m_text_max = max_length;
    m_text_backspace_timer = 0.0f;
}

void Game::end_text_input() { m_text_target = nullptr; }

void Game::update_text_input(float delta_time) {
    if (m_chat_open || !m_text_target) return;
    if (m_input_ptr->is_key_pressed(GLFW_KEY_BACKSPACE)) {
        Utf8::pop_back(*m_text_target);
        m_text_backspace_timer = 0.4f;
    } else if (m_input_ptr->is_key_held(GLFW_KEY_BACKSPACE)) {
        m_text_backspace_timer -= delta_time;
        if (m_text_backspace_timer <= 0.0f) {
            Utf8::pop_back(*m_text_target);
            m_text_backspace_timer = 0.04f;
        }
    }
}

void Game::on_text_char(unsigned int codepoint) {
    // Принимаем только то, что умеет рисовать шрифт HUD (ASCII + кириллица): иначе в строке
    // были бы невидимые символы. Лимиты длины — в символах, а не в байтах.
    if (!Utf8::is_supported_by_font(codepoint)) return;
    if (m_chat_open) {
        if (Utf8::length(m_chat_input) < k_chat_input_max) {
            Utf8::append(m_chat_input, codepoint);
            m_chat_history_index = -1;
        }
    } else if (m_text_target && Utf8::length(*m_text_target) < m_text_max) {
        Utf8::append(*m_text_target, codepoint);
    }
}

// ============================================================================
//  Окно инвентаря и контейнеры (одна универсальная панель слотов)
// ============================================================================
namespace {
    constexpr int k_hotbar_start = static_cast<int>(Inventory::k_panel_hotbar_start);
}

Game::Panel_View Game::build_inventory_panel() const {
    Panel_View v;
    const bool creative = m_game_mode == Game_Mode::Creative;
    if (creative) {
        static constexpr const char* category_keys[] = {
            "panel.category.building", "panel.category.decoration", "panel.category.nature",
            "panel.category.equipment", "panel.category.copper", "panel.category.mobs", "panel.inventory"
        };
        const size_t section = m_inventory_ptr->get_creative_category();
        v.layout = Panel_Layouts::inventory_creative(m_inventory_ptr->get_page_count(),
                                                     m_inventory_ptr->get_current_page(), k_hotbar_start,
                                                     static_cast<int>(section), tr(category_keys[section]));
        static constexpr Block_Types icons[]={Block_Types::Cobblestone,Block_Types::Torch,Block_Types::Rose,Block_Types::Iron_Helmet,Block_Types::Copper_Wire,Block_Types::Pig_Spawn_Egg,Block_Types::Chest};
        for(size_t i=0;i<7;++i){v.layout.category_icons[i]=make_hud_slot({icons[i],1});v.layout.category_icons[i].name=tr(category_keys[i]);}
    } else {
        v.layout = Panel_Layouts::inventory_survival(k_hotbar_start);
    }

    using namespace Panel_Layouts::Panel_Slot_Ids;
    for (const Hud_Panel_Slot& slot : v.layout.slots) {
        if (slot.id >= k_inventory_craft_base && slot.id < k_inventory_craft_base + k_inventory_craft_count) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_craft_slot(static_cast<size_t>(slot.id - k_inventory_craft_base))));
        } else if (slot.id == k_inventory_craft_output) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->peek_craft_output()));
        } else if (slot.id >= k_inventory_armor_base && slot.id < k_inventory_armor_base + k_inventory_armor_count) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_armor_slot(static_cast<size_t>(slot.id - k_inventory_armor_base))));
        } else if (slot.id >= k_creative_palette_base && slot.id < k_creative_palette_base + k_creative_palette_count) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_palette_slot(static_cast<size_t>(slot.id - k_creative_palette_base)), true));
        } else {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_panel_slot(static_cast<size_t>(slot.id))));
        }
    }
    return v;
}

void Game::draw_inventory_overlay() {
    Panel_View v = build_inventory_panel();
    v.layout.preview_model = !m_window_ptr->is_vulkan() && m_player_model.is_loaded();
    const glm::vec2 cursor = get_cursor_position();
    const int w = m_window_ptr->get_width(), h = m_window_ptr->get_height();
    const int hovered = Hud::get_panel_slot_at(w, h, v.layout, cursor.x, cursor.y);

    const Item_Stack carried = m_inventory_ptr->get_carried_stack();
    const Hud_Inventory_Slot carried_slot = make_hud_slot(carried, m_inventory_ptr->carried_is_infinite());
    m_hud_ptr->draw_panel_screen(w, h, m_renderer_ptr->get_texture_atlas(), v.layout, v.slots, hovered,
                                 carried.is_empty() ? nullptr : &carried_slot,
                                 cursor.x, cursor.y, v.title);
    if (v.layout.player_preview && v.layout.preview_model) draw_inventory_model_preview(v.layout);
}

// Модель игрока в окне инвентаря: своя камера, поворот покачивается. Рисуется поверх плоской рамки.
void Game::draw_inventory_model_preview(const Hud_Panel_Layout& layout) {
    if (m_window_ptr->is_vulkan()) return; // GL model preview not yet ported
    Shader* mob_shader = m_renderer_ptr->get_mob_shader();
    if (!mob_shader) return;
    const int w = m_window_ptr->get_width(), h = m_window_ptr->get_height();
    const Hud_Rect panel = Hud::get_panel_rect(w, h, layout);
    const float s = Hud::get_panel_scale(w, h, layout);
    const int x = static_cast<int>(std::floor(panel.x + layout.preview_rect.x * s));
    const int y_top = static_cast<int>(std::floor(panel.y + layout.preview_rect.y * s));
    const int rw = static_cast<int>(std::ceil(layout.preview_rect.w * s));
    const int rh = static_cast<int>(std::ceil(layout.preview_rect.h * s));
    if (rw <= 0 || rh <= 0) return;

    const float yaw = 25.0f * std::sin(static_cast<float>(glfwGetTime()) * 0.8f);
    const glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.9f, 3.6f), glm::vec3(0.0f, 0.9f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 projection = glm::perspective(glm::radians(30.0f), static_cast<float>(rw) / static_cast<float>(rh), 0.1f, 20.0f);

    m_renderer_ptr->begin_sub_viewport(x, y_top, rw, rh, h);
    m_player_model.render_preview(*mob_shader, view, projection, m_day_night_cycle.get_ambient_intensity(), yaw);
    m_renderer_ptr->end_sub_viewport(w, h);
}

void Game::inventory_click(bool right) {
    m_inventory_drag_origin=-1;
    const Panel_View v = build_inventory_panel();
    const glm::vec2 cursor = get_cursor_position();
    const int w = m_window_ptr->get_width(), h = m_window_ptr->get_height();

    const int category = Hud::get_panel_category_button_at(w, h, v.layout, cursor.x, cursor.y);
    if (category >= 0) {
        m_audio.play(Audio::Sound::Switch,glm::vec3(0),.35f,1,true);
        m_inventory_ptr->set_creative_category(static_cast<size_t>(category));
        return;
    }
    const int page_button = Hud::get_panel_page_button_at(w, h, v.layout, cursor.x, cursor.y);
    if (page_button >= 0) {
        m_audio.play(Audio::Sound::Switch,glm::vec3(0),.35f,1,true);
        inventory_change_page(page_button == 0 ? -1 : 1);
        return;
    }
    const int index = Hud::get_panel_slot_at(w, h, v.layout, cursor.x, cursor.y);
    if (index < 0) return;
    const int id = v.layout.slots[static_cast<size_t>(index)].id;

    using namespace Panel_Layouts::Panel_Slot_Ids;
    if(id==k_inventory_craft_output){
        auto ingredients=[&](){int n=0;for(size_t i=0;i<Inventory::k_craft_size;++i)n+=m_inventory_ptr->get_craft_slot(i).count;return n;};
        int before=ingredients();bool shift=!right&&(m_input_ptr->is_key_held(GLFW_KEY_LEFT_SHIFT)||m_input_ptr->is_key_held(GLFW_KEY_RIGHT_SHIFT));
        if(shift)m_inventory_ptr->quick_craft_output();else m_inventory_ptr->click_craft_output();
        if(ingredients()<before)m_audio.play(Audio::Sound::Craft,glm::vec3(0),.65f,2,true);
        return;
    }
    m_audio.play(Audio::Sound::Click,glm::vec3(0),.35f,1,true);
    auto is_craft_grid_id = [](int slot_id) {
        return slot_id >= k_inventory_craft_base && slot_id < k_inventory_craft_base + k_inventory_craft_count;
    };
    const bool shift = !right && (m_input_ptr->is_key_held(GLFW_KEY_LEFT_SHIFT) || m_input_ptr->is_key_held(GLFW_KEY_RIGHT_SHIFT));
    if(id==k_creative_trash){if(m_inventory_ptr->discard_carried_creative())m_audio.play(Audio::Sound::Trash,{},.6f,2,true);return;}
    if (id >= k_creative_palette_base && id < k_creative_palette_base + k_creative_palette_count) {
        if(m_inventory_ptr->discard_carried_creative()){m_audio.play(Audio::Sound::Trash,{},.6f,2,true);return;}
        m_inventory_ptr->click_palette_slot(static_cast<size_t>(id - k_creative_palette_base), right);
        if(!right&&m_inventory_ptr->has_carried_stack())m_inventory_drag_origin=id;
        return;
    }
    if (shift) {
        if (id >= 0 && id < static_cast<int>(Inventory::k_panel_slot_count)) m_inventory_ptr->quick_move_panel(static_cast<size_t>(id));
        else if (is_craft_grid_id(id)) m_inventory_ptr->quick_move_craft_slot(static_cast<size_t>(id - k_inventory_craft_base));
        else if (id == k_inventory_craft_output) m_inventory_ptr->quick_craft_output();
        return;
    }

    if (id >= 0 && id < static_cast<int>(Inventory::k_panel_slot_count)) {
        const bool pickup=!right&&!m_inventory_ptr->has_carried_stack();
        if (right) m_inventory_ptr->right_click_panel_slot(static_cast<size_t>(id));
        else m_inventory_ptr->click_panel_slot(static_cast<size_t>(id));
        if(pickup&&m_inventory_ptr->has_carried_stack()&&m_game_mode==Game_Mode::Creative)m_inventory_drag_origin=id;
    } else if (is_craft_grid_id(id)) {
        m_inventory_ptr->click_craft_slot(static_cast<size_t>(id - k_inventory_craft_base), right);
    } else if (id == k_inventory_craft_output) {
        m_inventory_ptr->click_craft_output();
    } else if (id >= k_inventory_armor_base && id < k_inventory_armor_base + k_inventory_armor_count) {
        const auto idx=static_cast<size_t>(id-k_inventory_armor_base);
        const auto before=m_inventory_ptr->get_armor_slot(idx);
        m_inventory_ptr->click_armor_slot(idx,right);
        const auto after=m_inventory_ptr->get_armor_slot(idx);
        if(before.type!=after.type||before.count!=after.count)m_audio.play(Audio::Sound::Equip,{},.55f,2,true);
    }
}

void Game::inventory_release() {
    if(m_inventory_drag_origin<0||m_input_ptr->is_mouse_button_held(GLFW_MOUSE_BUTTON_LEFT))return;
    const int origin=m_inventory_drag_origin;m_inventory_drag_origin=-1;
    if(!m_inventory_ptr->has_carried_stack())return;
    const auto v=build_inventory_panel();const auto p=get_cursor_position();
    const int index=Hud::get_panel_slot_at(m_window_ptr->get_width(),m_window_ptr->get_height(),v.layout,p.x,p.y);
    if(index>=0&&v.layout.slots[size_t(index)].id!=origin)inventory_click(false);
    m_inventory_drag_origin=-1;
}

void Game::inventory_change_page(int direction) {
    if (direction > 0) m_inventory_ptr->next_page();
    else m_inventory_ptr->previous_page();
}

void Game::on_inventory_opened(){m_audio.play(Audio::Sound::InventoryOpen,{},.55f,2,true);}
void Game::on_inventory_closed() {
    m_inventory_drag_origin=-1;
    m_audio.play(Audio::Sound::InventoryClose,{},.55f,2,true);
    // Если панель закрыли, держа стак на курсоре (или оставив предметы в сетке крафта),
    // всё раскладывается обратно по инвентарю, а не исчезает.
    m_inventory_ptr->drop_carried_into_inventory();
}

Game::Panel_View Game::build_container_panel() const {
    Panel_View v;
    const size_t own = m_container_session.get_container_slot_count();
    const size_t paired = m_open_container_paired ? m_open_container_paired->slots.size() : 0;
    const size_t content_count = own + paired;
    const int offset = static_cast<int>(content_count);

    switch (m_container_session.get_type()) {
    case Block_Entity_Type::Copper_Dispenser:
    case Block_Entity_Type::Copper_Dropper:
    case Block_Entity_Type::Hopper:
        v.title = m_container_session.get_type()==Block_Entity_Type::Hopper?"Hopper":m_container_session.get_type()==Block_Entity_Type::Copper_Dispenser?"Copper Dispenser":"Copper Dropper";
        v.layout = Panel_Layouts::chest(own, true, offset, k_hotbar_start);
        break;
    case Block_Entity_Type::Chest:
        v.title = m_carrier_cargo ? "Slime Jellyfish cargo ("+std::to_string(own/27)+"/3)" : tr(paired > 0 ? "panel.large_chest" : "panel.chest");
        v.layout = Panel_Layouts::chest(content_count, true, offset, k_hotbar_start);
        break;
    case Block_Entity_Type::Crafting_Table:
        v.title = tr("panel.crafting");
        v.layout = Panel_Layouts::crafting_table(own, true, offset, k_hotbar_start);
        break;
    case Block_Entity_Type::Anvil: {
        v.title="Anvil";
        v.layout=Panel_Layouts::anvil(offset,k_hotbar_start);
        const auto o=m_container_session.anvil_offer();
        v.layout.labels.push_back({o.result.is_empty()?"No result":("XP: "+std::to_string(o.cost)+" / Donor: "+std::to_string(o.donor_count)),{8.f,58.f}});
        const auto item=m_container_session.get_container_slot(0);
        if(m_anvil_editing)v.layout.labels.push_back({"Name: "+m_anvil_name_draft+"_",{8.f,70.f}});
        else if(!item.is_empty())v.layout.labels.push_back({"R: "+m_container_session.anvil_name().value_or(item.custom_name.empty()?get_block_props(item.type).name:item.custom_name),{8.f,70.f}});
        break;
    }
    case Block_Entity_Type::Enchanting_Table: {
        v.title = "Enchanting Table";
        v.layout = Panel_Layouts::enchanting_table(offset,k_hotbar_start);
        const Block_Types table = m_chunk_manager_ptr->get_block_world(
            m_open_container_pos.x,m_open_container_pos.y,m_open_container_pos.z);
        const int tier = Enchanting::tier_of(table);
        v.layout.enchant_table_tier = tier;
        v.layout.enchant_player_level = m_inventory_ptr->xp_level();
        v.layout.enchant_xp_progress = m_inventory_ptr->xp_progress();
        const Item_Stack input = m_container_session.get_container_slot(0);
        const Item_Stack lapis = m_container_session.get_container_slot(1);
        const auto options=Enchanting::offers(input,tier,m_enchant_seed);
        for (int i=0;i<3;++i) {
            const auto& option=options[static_cast<size_t>(i)];
            const bool resources=m_game_mode==Game_Mode::Creative ||
                (v.layout.enchant_player_level >= option.required_level && lapis.type==Block_Types::Lapis_Lazuli &&
                 lapis.count >= option.lapis_cost);
            v.layout.enchant_enabled[static_cast<size_t>(i)] = option.available && resources;
            v.layout.enchant_names[static_cast<size_t>(i)] = option.available
                ? std::string(Enchanting::name(option.kind))+" "+std::to_string(option.level) : "No enchant";
            v.layout.enchant_costs[static_cast<size_t>(i)] = "LV "+std::to_string(option.required_level)+
                "  XP "+std::to_string(option.xp_cost)+"  L "+std::to_string(option.lapis_cost);
        }
        break;
    }
    case Block_Entity_Type::Infusion_Station: {
        v.title = "Infusion Station — vessel / reagent / output";
        const auto* e=m_container_session.get_entity();
        v.layout=Panel_Layouts::furnace(own,0.f,e?std::clamp(e->cook_progress/Infusion::seconds,0.f,1.f):0.f,true,offset,k_hotbar_start);
        break;
    }
    case Block_Entity_Type::Furnace: {
        v.title = tr("panel.furnace");
        float flame = 0.0f, arrow = 0.0f;
        if (const Block_Entity* furnace = m_container_session.get_entity()) {
            if (furnace->is_burning() && furnace->burn_time_total > 0.0f) {
                flame = std::clamp(furnace->burn_time_left / furnace->burn_time_total, 0.0f, 1.0f);
            }
            const Item_Stack& in = furnace->slots[Block_Entity_Slots::furnace_input];
            const Smelting_Recipe* recipe = in.is_empty() ? nullptr : Smelting_Registry::get_instance().find(in.type);
            if (recipe && recipe->time_seconds > 0.0f) arrow = std::clamp(furnace->cook_progress / recipe->time_seconds, 0.0f, 1.0f);
        }
        v.layout = Panel_Layouts::furnace(own, flame, arrow, true, offset, k_hotbar_start);
        break;
    }
    case Block_Entity_Type::None:
        break;
    }

    for (const Hud_Panel_Slot& slot : v.layout.slots) {
        if (slot.id == Panel_Layouts::Panel_Slot_Ids::k_container_output) {
            v.slots.push_back(make_hud_slot(m_container_session.get_type()==Block_Entity_Type::Anvil?m_container_session.anvil_offer().result:m_container_session.peek_crafting_output()));
        } else if (slot.id < offset) {
            const size_t k = static_cast<size_t>(slot.id);
            v.slots.push_back(k < own ? make_hud_slot(m_container_session.get_container_slot(k))
                                      : make_hud_slot(m_open_container_paired->slots[k - own]));
        } else {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->get_panel_slot(static_cast<size_t>(slot.id - offset))));
        }
    }
    return v;
}

void Game::load_villagers() {
    m_villages.clear();
    if(m_world_settings.dimension!="overworld") return;
    std::ifstream in(dimension_data_file("villagers"));
    if(!in)return;
    const std::string saved{std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
    m_villages.deserialize(saved);
}

Game::Panel_View Game::build_trade_panel() const {
    Panel_View v;
    const Village_System::Resident* resident=m_villages.trader();
    if(!resident)return v;
    v.title=std::string("Trade - ")+Village::name(resident->profession);
    v.layout.size={176.0f,200.0f};
    v.layout.labels.push_back({"Offers",{8.0f,8.0f}});
    const auto offers=Village::offers(resident->profession);
    for(int n=0;n<3;++n) {
        const auto offer=offers[static_cast<size_t>(n)];
        if(offer.cost==0 || offer.result==0)continue;
        const float y=22.0f+n*25.0f;
        v.layout.slots.push_back({{22.0f,y},600+n,false});
        v.slots.push_back(make_hud_slot(Item_Stack{static_cast<Block_Types>(offer.cost),offer.cost_count}));
        v.layout.labels.push_back({"=>",{92.0f,y+4.0f}});
        v.layout.slots.push_back({{128.0f,y},700+n,true});
        v.slots.push_back(make_hud_slot(Item_Stack{static_cast<Block_Types>(offer.result),offer.result_count}));
    }
    v.layout.labels.push_back({"Inventory",{8.0f,102.0f}});
    // Trade slots don't store player items. The inventory remains the same 36 slots.
    Panel_Layouts::append_player_slots(v.layout,8.0f,114.0f,172.0f,true,1000,k_hotbar_start);
    for(size_t index=0;index<Inventory::k_panel_slot_count;++index)
        v.slots.push_back(make_hud_slot(m_inventory_ptr->get_panel_slot(index)));
    return v;
}

void Game::draw_container_overlay() {
    if(m_villages.trade_open()) {
        const Panel_View v=build_trade_panel();
        const glm::vec2 cursor=get_cursor_position();
        const int w=m_window_ptr->get_width(),h=m_window_ptr->get_height();
        const int hovered=Hud::get_panel_slot_at(w,h,v.layout,cursor.x,cursor.y);
        const Item_Stack carried=m_inventory_ptr->get_carried_stack();
        const Hud_Inventory_Slot carried_slot=make_hud_slot(carried);
        m_hud_ptr->draw_panel_screen(w,h,m_renderer_ptr->get_texture_atlas(),v.layout,v.slots,hovered,
            carried.is_empty()?nullptr:&carried_slot,cursor.x,cursor.y,v.title);
        return;
    }
    if (!m_container_session.is_open()) return;
    const Panel_View v = build_container_panel();
    const glm::vec2 cursor = get_cursor_position();
    const int w = m_window_ptr->get_width(), h = m_window_ptr->get_height();
    const int hovered = Hud::get_panel_slot_at(w, h, v.layout, cursor.x, cursor.y);

    const Item_Stack carried = m_container_session.get_carried();
    const Hud_Inventory_Slot carried_slot = make_hud_slot(carried);
    m_hud_ptr->draw_panel_screen(w, h, m_renderer_ptr->get_texture_atlas(), v.layout, v.slots, hovered,
                                 carried.is_empty() ? nullptr : &carried_slot, cursor.x, cursor.y, v.title);
}

void Game::container_click(bool right) {
    if(m_villages.trade_open()) {
        const Panel_View v=build_trade_panel();
        const glm::vec2 cursor=get_cursor_position();
        const int index=Hud::get_panel_slot_at(m_window_ptr->get_width(),m_window_ptr->get_height(),
            v.layout,cursor.x,cursor.y);
        if(index<0)return;
        const int id=v.layout.slots[static_cast<size_t>(index)].id;
        if(id>=700 && id<703) {
            std::string feedback;
            if(m_villages.trade(id-700,*m_inventory_ptr,feedback))m_audio.play(Audio::Sound::Trade,glm::vec3(0),.8f,2,true);
            if(!feedback.empty())push_chat_message(feedback);
        } else if(id>=1000 && id<1000+static_cast<int>(Inventory::k_panel_slot_count)) {
            const size_t slot=static_cast<size_t>(id-1000);
            const bool shift=!right && (m_input_ptr->is_key_held(GLFW_KEY_LEFT_SHIFT) ||
                                        m_input_ptr->is_key_held(GLFW_KEY_RIGHT_SHIFT));
            if(shift)m_inventory_ptr->quick_move_panel(slot);
            else if(right)m_inventory_ptr->right_click_panel_slot(slot);
            else m_inventory_ptr->click_panel_slot(slot);
        }
        return;
    }
    if (!m_container_session.is_open()) return;
    const Panel_View v = build_container_panel();
    const glm::vec2 cursor = get_cursor_position();
    if (m_container_session.get_type()==Block_Entity_Type::Enchanting_Table) {
        const int option_index = Hud::get_panel_enchant_button_at(m_window_ptr->get_width(),
            m_window_ptr->get_height(),v.layout,cursor.x,cursor.y);
        if (option_index>=0) {
            if (v.layout.enchant_enabled[static_cast<size_t>(option_index)]) {
                Block_Entity* table=m_container_session.get_entity_mutable();
                const int tier=Enchanting::tier_of(m_chunk_manager_ptr->get_block_world(
                    m_open_container_pos.x,m_open_container_pos.y,m_open_container_pos.z));
                if (table && tier>0 && table->slots.size()==2) {
                    Item_Stack& item=table->slots[0];
                    Item_Stack& lapis=table->slots[1];
                    const auto options=Enchanting::offers(item,tier,m_enchant_seed);
                    const auto& option=options[static_cast<size_t>(option_index)];
                    const bool creative=m_game_mode==Game_Mode::Creative;
                    if (option.available && (creative ||
                       (m_inventory_ptr->xp_level()>=option.required_level &&
                        lapis.type==Block_Types::Lapis_Lazuli && lapis.count>=option.lapis_cost))) {
                        if (Enchanting::apply(item,option.kind,option.level)) {
                            if (!creative) {
                                lapis.count-=option.lapis_cost;
                                if (lapis.count==0) lapis=Item_Stack{};
                                m_inventory_ptr->spend_levels(option.xp_cost);
                            }
                            m_audio.play(Audio::Sound::Enchant,glm::vec3(0),.85f,3,true);
                            m_enchant_seed=m_enchant_seed*1664525u+1013904223u;
                            push_chat_message(std::string("Enchanted: ")+Enchanting::name(option.kind)+" "+
                                std::to_string(option.level));
                        }
                    }
                }
            }
            return;
        }
    }
    const int index = Hud::get_panel_slot_at(m_window_ptr->get_width(), m_window_ptr->get_height(),
                                             v.layout, cursor.x, cursor.y);
    if (index < 0) return;
    const int id = v.layout.slots[static_cast<size_t>(index)].id;
    const size_t session_index = id == Panel_Layouts::Panel_Slot_Ids::k_container_output ? Container_Session::k_output_slot : static_cast<size_t>(id);
    const bool shift = !right && (m_input_ptr->is_key_held(GLFW_KEY_LEFT_SHIFT) || m_input_ptr->is_key_held(GLFW_KEY_RIGHT_SHIFT));
    if(m_container_session.get_type()==Block_Entity_Type::Anvil&&session_index==Container_Session::k_output_slot){
        if(m_container_session.take_anvil_output(*m_inventory_ptr,shift))m_audio.play(Audio::Sound::Enchant,{},.65f,2,true);
        return;
    }
    const bool crafting=m_container_session.has_output_slot()&&session_index==Container_Session::k_output_slot;
    auto ingredients=[&](){int n=0;if(crafting)for(size_t i=0;i<m_container_session.get_container_slot_count();++i)n+=m_container_session.get_container_slot(i).count;return n;};
    int before=ingredients();
    if (shift) m_container_session.quick_move(session_index, *m_inventory_ptr, m_open_container_paired);
    else m_container_session.click_slot(session_index, *m_inventory_ptr, m_open_container_paired, right);
    m_audio.play(crafting&&ingredients()<before?Audio::Sound::Craft:Audio::Sound::Click,glm::vec3(0),.45f,2,true);
}

bool Game::handle_anvil_name_input(){
    if(m_container_session.get_type()!=Block_Entity_Type::Anvil)return false;
    if(m_anvil_editing){
        if(m_input_ptr->is_key_pressed(GLFW_KEY_ESCAPE)){m_anvil_editing=false;end_text_input();}
        else if(m_input_ptr->is_key_pressed(GLFW_KEY_ENTER)||m_input_ptr->is_key_pressed(GLFW_KEY_KP_ENTER)){
            m_container_session.set_anvil_name(m_anvil_name_draft);m_anvil_editing=false;end_text_input();
        }
        return true;
    }
    const auto item=m_container_session.get_container_slot(0);
    if(m_input_ptr->is_key_pressed(GLFW_KEY_R)&&Anvil::target(item)){
        m_anvil_name_draft=m_container_session.anvil_name().value_or(item.custom_name);
        m_anvil_editing=true;begin_text_input(&m_anvil_name_draft,24);return true;
    }
    return false;
}

void Game::close_container() {
    if(m_anvil_editing){m_anvil_editing=false;end_text_input();}
    if(m_container_session.is_open())m_audio.play(m_container_session.get_type()==Block_Entity_Type::Chest?Audio::Sound::Chest:Audio::Sound::Click,glm::vec3(0),.55f,2,true);
    m_villages.close_trade();
    m_inventory_ptr->drop_carried_into_inventory();
    if(m_container_session.is_open()){
        // Cursor is part of the session, not the player inventory. Preserve overflow.
        auto carried=m_container_session.get_carried();
        if(!carried.is_empty()){
            const int added=m_inventory_ptr->try_add_stack(carried);carried.count-=added;
            if(!carried.is_empty()&&m_carrier_cargo&&m_mobs.ridden_cargo())for(auto& slot:m_carrier_cargo->slots)if(slot.is_empty()){slot=carried;carried={};break;}
            if(!carried.is_empty()&&m_dropped_items_ptr)m_dropped_items_ptr->spawn_from_mob(m_player_ptr->get_position(),carried);
            m_container_session=Container_Session{};
        }
    }
    m_container_session.close(*m_inventory_ptr);m_carrier_cargo.reset();
    m_open_container_paired = nullptr;
}

bool Game::is_camera_underwater(const glm::vec3& eye) const {
    if (!m_chunk_manager_ptr) return false;
    const Block_Types block = m_chunk_manager_ptr->get_block_world(
        static_cast<int>(std::floor(eye.x)),
        static_cast<int>(std::floor(eye.y)),
        static_cast<int>(std::floor(eye.z))
    );
    return get_block_props(block).state == Block_State::Liquid;
}

void Game::reload_world(const std::string& generation_folder) {
    m_tick.reset();
    m_player_next_attack_tick = m_next_projectile_tick = 0;
    m_bow_charge=m_drink_progress=0.f;m_use_slot=-1;m_use_item=Block_Types::Air;
    m_jump_pending = false;
    m_vulkan_chunk_feed.clear();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_vulkan_game_mirror->detachWorld();
#endif
    // A reload destroys the chunk namespace. Do not let old pending edits survive it.
    m_pending_portal_type.clear();
    m_pending_command_portal_type.clear();
    const glm::vec3 player_pos = m_player_ptr->get_position();
    int spawn_x = static_cast<int>(std::floor(player_pos.x));
    int spawn_z = static_cast<int>(std::floor(player_pos.z));

    // Quiesce generation/meshing/disk-reader threads before releasing old
    // dimension data. clear() cannot safely race with workers from the old world.
    LOG_INFO("World reload: waiting for old streaming workers");
    m_chunk_manager_ptr->prepare_for_reload();
    LOG_INFO("World reload: old workers stopped; flushing changed chunks");
    m_chunk_manager_ptr->clear();
    LOG_INFO("World reload: old chunks cleared; invalidating render caches");
    if(is_container_open())close_container();
    if(m_mobs.is_riding())apply_mob_result(m_mobs.dismount(false,mob_view(),Mob_Blocked_Fn{}));
    m_mobs.clear();
    m_villages.clear();
    load_villagers();
    {std::ifstream pets(dimension_data_file("pets"));if(pets)m_mobs.load_pets(pets);}
    {std::ifstream wild(dimension_data_file("wild_mobs"));if(wild)m_mobs.load_wild(wild);}
    {std::ifstream bosses(dimension_data_file("bosses"));if(bosses)m_mobs.load_bosses(bosses);}
    if(m_world_settings.dimension=="overworld"){std::ifstream carriers(dimension_data_file("carriers"));if(carriers)m_mobs.load_carriers(carriers);}
    m_mobs.reset_timers();
    m_logic = Logic_Manager{};
    {std::ifstream logic(dimension_data_file("copper_logic"));
        if(logic&&!m_logic.load(logic))LOG_ERROR("Invalid Copper Logic snapshot; rebuilding from loaded blocks");}
    m_copper_visual_tick.reset();
    m_copper_wire_visual.clear();
    m_logic_scan_timer = 0;
    load_dimension_fire();
    m_crops_ptr = std::make_unique<Crop_Manager>();
    m_saplings_ptr = std::make_unique<Sapling_Manager>();
    m_block_interaction_ptr->set_crop_manager(m_crops_ptr.get());
    m_block_interaction_ptr->set_sapling_manager(m_saplings_ptr.get());
    {
        std::ifstream crops(dimension_data_file("crops"));
        if (crops) {
            const std::string data{std::istreambuf_iterator<char>(crops), std::istreambuf_iterator<char>()};
            m_crops_ptr->deserialize(data);
        }
        std::ifstream saplings(dimension_data_file("saplings"));
        if (saplings) {
            const std::string data{std::istreambuf_iterator<char>(saplings), std::istreambuf_iterator<char>()};
            m_saplings_ptr->deserialize(data);
        }
    }
    // Предметы лежали в старом мире (другой пресет генерации) — в новом им делать нечего.
    if (m_dropped_items_ptr) m_dropped_items_ptr->clear();
    for (const glm::ivec3& position : m_chunk_manager_ptr->take_unloaded_chunk_positions()) {
        m_renderer_ptr->invalidate_chunk_cache(position);
        m_vulkan_chunk_feed.chunkUnloaded({(m_world_generator?static_cast<int32_t>(m_world_generator->get_dimension_id()):0), position.x, position.y, position.z});
    }
    m_chunk_manager_ptr.reset();
    m_world_generator = std::make_unique<World_Generator>(generation_folder, m_world_settings.seed,
                                                        dimension_from_name(m_world_settings.dimension));
    m_world_generator->set_biome(biome_from_name(m_world_settings.biome));
    m_world_generator->set_generation_algorithm(m_world_settings.generation_algorithm);
    m_mobs.set_biome_lookup([this](int x, int y, int z) { return m_world_generator->get_biome_name(x, y, z); });
    m_chunk_manager_ptr = std::make_unique<Chunk_Manager>();
    m_chunk_manager_ptr->set_block_change_listener([this](glm::ivec3 p){
        // Снимок состояния источника нужен для кратких NC-фронтов.
        m_logic.notify_block_changed(p,
            m_chunk_manager_ptr->get_block_world(p.x,p.y,p.z),
            m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z));
    });
    m_chunk_manager_ptr->set_vulkan_primary(m_window_ptr->is_vulkan());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_chunk_manager_ptr->set_vulkan_worldgen(&m_vulkan_game_mirror->worldgenRuntime());
#endif
    // Пересоздание менеджера не должно сбрасывать дальность прорисовки к значению
    // по умолчанию — иначе выбранная в настройках дальность терялась при смене
    // пресета генерации (F6).
    m_chunk_manager_ptr->set_gpu_generation_cpu_radius(m_render_distance);
    apply_vertical_distance();
    m_chunk_manager_ptr->set_world_generator(*m_world_generator);
    m_chunk_manager_ptr->set_texture_atlas(m_renderer_ptr->get_texture_atlas());
    m_chunk_manager_ptr->set_world_storage(m_world_file, m_world_generator->get_storage_key());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_vulkan_game_mirror->attachWorld(*m_chunk_manager_ptr);
#endif
    apply_render_distances();
    LOG_INFO("World reload: new generator and streaming workers created");

    // Игрок остаётся в своей колонке; в мире без земли find_spawn_surface сдвинет его к ближайшему острову.
    const int spawn_y = m_world_generator->find_spawn_surface(spawn_x, spawn_z) + 2;
    int respawn_x = 8, respawn_z = 8;
    const int respawn_y = m_world_generator->find_spawn_surface(respawn_x, respawn_z) + 2;
    m_spawn_position = glm::vec3(static_cast<float>(respawn_x),
                                 static_cast<float>(respawn_y), static_cast<float>(respawn_z));
    const Dimension_Info& dim = m_world_generator->get_dimension();
    m_day_night_cycle.set_frozen(dim.time_mode == Time_Mode::Fixed);
    m_day_night_cycle.set_normalized_time(dim.time_mode == Time_Mode::Fixed
        ? dim.fixed_time : m_world_settings.day_time);
    if (dim.time_mode == Time_Mode::Cycle) m_day_night_cycle.set_day_count(m_world_settings.day_count);
    m_player_ptr->set_position(glm::vec3(
        static_cast<float>(spawn_x),
        static_cast<float>(spawn_y),
        static_cast<float>(spawn_z)
    ));

    const int player_cx = static_cast<int>(std::floor(spawn_x / static_cast<float>(Config::chunk_size)));
    const int player_cz = static_cast<int>(std::floor(spawn_z / static_cast<float>(Config::chunk_size)));

    // A generation-preset reload is another cold-cache entry point. Warm this region before
    // asking the manager for its first chunk column; otherwise its first column waits on the
    // entire regional hydrology solve despite the column worker itself being asynchronous.
    m_world_generator->prewarm_generation_region_for_chunk(player_cx, player_cz);

    m_chunk_manager_ptr->update_player_position(
        static_cast<float>(spawn_x),
        static_cast<float>(spawn_y),
        static_cast<float>(spawn_z)
    );

    m_camera_ptr->set_position(
        m_player_ptr->get_position() + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f)
    );

    reset_player_interpolation();
    LOG_INFO("Switched world generation to " + generation_folder);
}

// --- Тики -------------------------------------------------------------------------------
// Системы, которые живут в тиках (20 в секунду). Порядок: Pre -> Simulate -> Post.
// Животные — отдельным модулем (mobs/Mobs_Update.h). Ввод, камера и отрисовка сюда не входят.
namespace {
    struct World_Command { std::string line; };
    struct Combat_Damage { int damage; };
    struct Jellyfish_Sting { int damage; };
    struct Copper_Interact { glm::ivec3 position; };
    struct Copper_Placed { glm::ivec3 position; };
    struct Copper_Triggered { glm::ivec3 position; };
}
void Game::register_tick_systems() {
    m_tick.events().subscribe<World_Command>([this](const World_Command& e) { run_command(e.line); });
    m_tick.events().subscribe<Jellyfish_Sting>([this](const Jellyfish_Sting& e) {
        if(m_game_mode==Game_Mode::Survival && m_player_ptr->is_alive()){m_player_ptr->take_damage(e.damage);m_audio.play(Audio::Sound::Sting,glm::vec3(0),.85f,4,true);}
    });
    m_tick.events().subscribe<Combat_Damage>([this](const Combat_Damage& e) { apply_combat_damage(e.damage); });
    m_tick.events().subscribe<Broken_Block_Event>([this](const Broken_Block_Event& e) { handle_broken_block(e); });
    m_tick.events().subscribe<Thrown_Hit>([this](const Thrown_Hit& hit) {
        using B=Block_Types;
        auto& chunks=*m_chunk_manager_ptr;
        const auto read=[&](glm::ivec3 p)->std::optional<B>{auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);if(!chunks.is_chunk_loaded(c.x,c.y,c.z))return {};return chunks.get_block_world(p.x,p.y,p.z);};
        const auto visible=[&](glm::vec3 from,glm::vec3 to){return Hostile_Extras::clear_segment(from,to,[&](glm::ivec3 p){auto b=read(p);return b&&!get_block_props(*b).is_solid;});};
        const bool survival=m_game_mode==Game_Mode::Survival;
        if(hit.type==B::Rift_Crystal&&!hit.hostile){
            if(!m_player_ptr->is_alive()||m_spectator||m_mobs.is_riding())return;
            const auto fits=[&](glm::vec3 p){const float r=Config::player_width*.5f-.001f;
                auto lo=glm::ivec3(glm::floor(p+glm::vec3(-r,.001f,-r))),hi=glm::ivec3(glm::floor(p+glm::vec3(r,m_player_ptr->get_height()-.001f,r)));
                for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){auto b=read({x,y,z});if(!b||get_block_props(*b).is_solid||get_block_props(*b).state==Block_State::Liquid||*b==B::Fire||*b==B::Nether_Portal||*b==B::End_Portal)return false;}return true;};
            // Try a nearby supported position on the visible side of the impact. Never generate terrain.
            for(int down=0;down<=3;++down)for(auto offset:{glm::vec2(0),glm::vec2(.45f,0),glm::vec2(-.45f,0),glm::vec2(0,.45f),glm::vec2(0,-.45f)}){
                glm::vec3 p(hit.position.x+offset.x,std::floor(hit.position.y)+.01f-float(down),hit.position.z+offset.y);
                auto b=read(glm::ivec3(glm::floor(p-glm::vec3(0,.08f,0))));
                if(b&&get_block_props(*b).is_solid&&fits(p)&&visible(hit.position,p+glm::vec3(0,.15f,0))){teleport_player(p);m_audio.play(Audio::Sound::RiftScarab,p,.8f,3);return;}
            }
            m_audio.play(Audio::Sound::Crystal,hit.position,.5f,2);return;
        }
        if(hit.type==B::Arrow||hit.type==B::Snowball){
            const float damage=hit.type==B::Arrow?(hit.damage>0.f?hit.damage:6.f):1.f;
            m_audio.play(hit.type==B::Arrow?Audio::Sound::Hit:Audio::Sound::Snow,hit.position,.65f,2);
            if(hit.hostile){if(hit.entity&&survival&&!m_spectator&&m_player_ptr->is_alive())m_tick.events().emit(Combat_Damage{hit.automated?static_cast<int>(damage):4});return;}
            if(hit.entity){
                const float mob=m_mobs.aim(hit.segment_start,hit.direction,hit.reach);
                const float villager=m_world_settings.dimension=="overworld"?m_villages.aim(hit.segment_start,hit.direction,hit.reach):-1.f;
                if(villager>=0.f&&(mob<0.f||villager<=mob)){std::string feedback;m_villages.interact(false,true,hit.segment_start,{},survival,feedback,damage);}
                else if(mob>=0.f){
                Mob_Interact_Input input;input.left_click=true;input.block_targets_entity=true;input.survival=survival;input.projectile_damage=damage;input.player=mob_view();input.player.position=hit.segment_start;
                apply_mob_result(m_mobs.interact(input,*m_dropped_items_ptr));}
                m_mobs.aim(m_camera_ptr->get_position(),m_camera_ptr->get_front());
                if(m_world_settings.dimension=="overworld")m_villages.aim(m_camera_ptr->get_position(),m_camera_ptr->get_front(),Config::player_attack_reach);
            }else if(!hit.entity&&survival&&hit.type==B::Arrow)m_dropped_items_ptr->spawn({B::Arrow,1},hit.position,glm::vec3(0),.5f);
            return;
        }
        const auto potion=potion_of(hit.type);if(!potion)return;
        m_audio.play(Audio::Sound::Potion,hit.position,.75f,3);
        if(!hit.hostile||hit.automated){m_mobs.splash_potion(hit.position,Config::potion_splash_radius,*potion,visible);if(m_world_settings.dimension=="overworld")m_villages.splash_potion(hit.position,Config::potion_splash_radius,*potion,visible);}
        if(!m_player_ptr->is_alive()||m_spectator||(hit.hostile&&!hit.automated&&!survival))return;
        const auto feet=m_player_ptr->get_position();const float r=Config::player_width*.5f;
        const auto closest=glm::clamp(hit.position,feet-glm::vec3(r,0,r),feet+glm::vec3(r,m_player_ptr->get_height(),r));
        const float d=glm::distance(closest,hit.position);
        if(d<=Config::potion_splash_radius&&visible(hit.position,closest)){
            m_player_ptr->effects().apply(potion->effect,potion->duration*std::clamp(1.f-d/Config::potion_splash_radius,.25f,1.f),potion->amplifier);
            if(hit.hostile&&!hit.automated)m_tick.events().emit(Combat_Damage{3});
        }
    });
    m_tick.events().subscribe<Copper_Interact>([this](const Copper_Interact& e) {
        auto world = make_chunk_world(*m_chunk_manager_ptr); m_logic.interact(world, e.position);
        m_audio.play(Audio::Sound::Click,glm::vec3(e.position)+glm::vec3(.5f),.6f,2);
    });
    m_tick.events().subscribe<Copper_Placed>([this](const Copper_Placed& e) { m_logic.track(e.position); });
    m_tick.events().subscribe<Copper_Triggered>([this](const Copper_Triggered& e) {
        m_tnt.arm(e.position,m_tick.current_tick(),1);
    });
    using Phase = Tick_Phase;
    // Capture before every tick, including catch-up ticks in the same frame.
    m_tick.add("player_visual_snapshot", Phase::Input, -100, [this](float) {
        m_previous_player_pose = current_player_pose();
        m_audio.beginTick();
    });
    m_tick.add("player_physics", Phase::Physics, 0, [this](float dt) { tick_player_physics(dt); });
    m_tick.add("player_actions", Phase::Input, 0, [this](float dt) {
        m_input_ptr->begin_tick_input();
        m_mobs.advance_attack_cooldown(dt);
        m_tool_impulse_cooldown = std::max(0.0f, m_tool_impulse_cooldown - dt);
        if (m_tick_player_actions && !is_container_open()) tick_player_actions(dt);
        m_input_ptr->end_tick_input();
    });
    m_tick.add("target_refresh", Phase::Post, 90, [this](float) {
        m_mobs.aim(m_camera_ptr->get_position(), m_camera_ptr->get_front());
        if (m_world_settings.dimension == "overworld") m_villages.aim(m_camera_ptr->get_position(),m_camera_ptr->get_front(),Config::player_attack_reach);
    });
    m_tick.add("minimap", Phase::Post, 95, [this](float) {
        m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);
        if(!m_minimap.enabled||!minimap_item_allowed())return;
        Minimap::GpuTile gpuTile;Minimap::GpuCaveTile gpuCave;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if(m_vulkan_game_mirror){gpuTile=[this](int x,int z,std::array<uint32_t,64>& tile){return m_vulkan_game_mirror->minimapTile(static_cast<int>(m_world_generator->get_dimension_id()),x,z,tile);};gpuCave=[this](int x,int z,int y,std::array<uint32_t,64>& tile){return m_vulkan_game_mirror->minimapCaveTile(static_cast<int>(m_world_generator->get_dimension_id()),x,z,y,tile);};}
#endif
        const auto mp=m_player_ptr->get_position();m_minimap.tick(*m_chunk_manager_ptr,mp,gpuTile,gpuCave);
        const int mx=int(std::floor(mp.x)),my=int(std::floor(mp.y)),mz=int(std::floor(mp.z));
        if(m_minimap.biome_info&&m_tick.current_tick()%20==0){const auto& dim=get_dimension_info(m_world_generator->get_dimension_id());if(dim.terrain==Terrain_Mode::Nether)m_minimap.information_biome=m_world_generator->get_biome_name(mx,my,mz);
            else if(dim.terrain!=Terrain_Mode::Noise)m_minimap.information_biome=dim.display_name;else if(auto biome=m_world_generator->try_biome_id(mx,my,mz))m_minimap.information_biome=biome_name(*biome);else m_minimap.information_biome="Biome: unknown";}
        if(m_minimap.light_info){int cx=Minimap::floor_div(mx,32),cy=Minimap::floor_div(my,32),cz=Minimap::floor_div(mz,32);auto* c=m_chunk_manager_ptr->get_chunk(cx,cy,cz);m_minimap.information_light=c?"Light: "+std::to_string(c->get_light(mx-cx*32,my-cy*32,mz-cz*32)):"Light: unknown";}
        if(m_minimap.time_info){int minutes=int(std::fmod(m_day_night_cycle.get_normalized_time()*24.f+6.f,24.f)*60.f);int hours=minutes/60;int display=m_minimap.time_12h?(hours%12?hours%12:12):hours;m_minimap.information_time="Time: "+std::to_string(display)+":"+(minutes%60<10?"0":"")+std::to_string(minutes%60)+(m_minimap.time_12h?(hours<12?" AM":" PM"):"");}
        if(m_minimap.angles_info)m_minimap.information_angles="Yaw "+std::to_string(int(m_camera_ptr->get_yaw()))+" Pitch "+std::to_string(int(m_camera_ptr->get_pitch()));
        m_minimap_entities.clear();
        if(m_minimap.radar&&!m_minimap.fair_play){
            m_mobs.minimap_positions(m_minimap_entities);
            if(m_world_settings.dimension=="overworld")m_villages.minimap_positions(m_minimap_entities);
            for(const auto& item:m_dropped_items_ptr->get_items())if(!item.collecting&&!item.shattered&&m_minimap_entities.size()<4096)
                m_minimap_entities.push_back({item.position,0xe84b4b,"Item",Minimap::Kind::Item});
        }
    });
    m_tick.add("audio", Phase::Post, 98, [this](float dt) { tick_audio(dt); });
    m_tick.add("portal", Phase::Post, 100, [this](float dt) { tick_portal_travel(dt); });
    m_tick.add("day_night", Phase::Pre, 0, [this](float dt) {
        OC_ZONE("Tick::day_night");
        m_day_night_cycle.update(dt);
        m_weather.update(dt);
    });
    m_tick.add("hunger", Phase::Pre, 10, [this](float dt) {
        OC_ZONE("Tick::hunger");
        m_player_ptr->update_hunger(dt);
    });
    m_tick.add("block_entities", Phase::Simulate, 0, [this](float dt) {
        OC_ZONE("Tick::block_entities");
        Chunk_Manager::Furnace_Audio_Batch audio;audio.listener=m_camera_ptr->get_position();
        m_chunk_manager_ptr->update_block_entities(dt,m_audio.available()&&m_audio.volume()>0.f?&audio:nullptr);
        for(unsigned i=0;i<audio.count;++i){const auto& e=audio.events[i];m_audio.play(e.completed?Audio::Sound::Furnace:Audio::Sound::Ignite,glm::vec3(e.position)+glm::vec3(.5f),.65f,1);}
    });
    m_tick.add("fluids", Phase::Simulate, 10, [this](float dt) {
        OC_ZONE("Tick::fluids");
        m_chunk_manager_ptr->update_fluids(dt);
    });
    m_tick.add("fire", Phase::Simulate, 15, [this](float dt) {
        OC_ZONE("Tick::fire");
        m_fire.tick(dt, *m_chunk_manager_ptr);
        m_fire_damage_timer -= dt;
        if (m_fire_damage_timer > 0.f || m_dimension_landing) return;
        m_fire_damage_timer = 1.f;
        if (m_game_mode == Game_Mode::Survival && m_player_ptr->is_alive()) {
            const int n=Environment_Damage::contact_body(*m_chunk_manager_ptr,m_player_ptr->get_position(),Config::player_width*.5f,m_player_ptr->get_height(),m_player_ptr->effects());
            if(n)m_player_ptr->take_damage(n);
        }
        m_mobs.damage_environment(m_player_ptr->get_position(),*m_chunk_manager_ptr);
        if(m_world_settings.dimension=="overworld")m_villages.damage_environment(m_player_ptr->get_position(),*m_chunk_manager_ptr);
        // Nearby flames are enumerated only for audio; damage is sampled once per body.
        unsigned audible=0;
        m_fire.for_each_near(m_player_ptr->get_position(), 16.f, 16,
            [this,&audible](const glm::vec3& flame) {
                if(audible++<2)m_audio.play(Audio::Sound::Fire,flame,.50f,1);
            });
    });
    m_tick.add("mobs", Phase::Simulate, 20, [this](float dt) {
        OC_ZONE("Tick::mobs");
        apply_mob_result(m_mobs.update_tick(dt, mob_view(), *m_chunk_manager_ptr));
    });
    m_tick.add("villages", Phase::Simulate, 24, [this](float dt) {
        if (m_world_settings.dimension != "overworld" || m_dimension_landing) return;
        const auto hostiles=m_mobs.hostile_positions();
        const auto village_result=m_villages.tick(dt,m_player_ptr->get_position(),
            m_day_night_cycle.get_normalized_time()>=Config::night_start_normalized,
            *m_chunk_manager_ptr,m_mobs.navigation(),hostiles,
            [this](const glm::vec3& from,float radius,float damage) {
                return m_mobs.damage_hostile_near(from,radius,damage);
            },m_player_ptr->effects().visibility_factor(),m_crops_ptr.get());
        if (m_dropped_items_ptr) for (const auto& [position,item]:village_result.farm_drops)
            m_dropped_items_ptr->spawn_from_mob(position,item);
        if(m_game_mode==Game_Mode::Survival && m_player_ptr->is_alive() && village_result.player_damage>0) {
            Mob_Result damage;
            damage.player_damage=village_result.player_damage;
            apply_mob_result(damage);
        }
    });
    m_tick.add("crops", Phase::Simulate, 30, [this](float dt) {
        OC_ZONE("Tick::crops");
        if (!m_crops_ptr) return;
        std::vector<glm::ivec3> changed_blocks;
        m_crops_ptr->update(dt, *m_chunk_manager_ptr, changed_blocks,
            m_world_settings.dimension=="overworld" && m_weather.get_weather()==Weather::Rain);
        for (const glm::ivec3& pos : changed_blocks) {
            invalidate_block_mesh(pos.x, pos.y, pos.z, *m_chunk_manager_ptr, *m_renderer_ptr);
        }
        });
    m_tick.add("saplings", Phase::Simulate, 35, [this](float dt) {
        OC_ZONE("Tick::saplings");
        if (!m_saplings_ptr) return;
        std::vector<glm::ivec3> changed_blocks;
        m_saplings_ptr->update(dt, *m_chunk_manager_ptr, changed_blocks);
        for (const glm::ivec3& pos : changed_blocks) {
            invalidate_block_mesh(pos.x, pos.y, pos.z, *m_chunk_manager_ptr, *m_renderer_ptr);
        }
    });
    // Медная логика: медно-тики, поиск узлов вокруг игрока (раз в секунду), обновление мешей.
    m_tick.add("copper_logic", Phase::Simulate, 37, [this](float dt) {
        OC_ZONE("Tick::copper_logic");
        auto logic_world = make_chunk_world(*m_chunk_manager_ptr);
        { // One copper simulation step per fixed game tick.
            auto& chunks=*m_chunk_manager_ptr;
            logic_world.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
                std::vector<std::pair<glm::ivec3,Block_Types>> writes;
                std::vector<uint8_t> metadata;
                writes.reserve(edits.size());metadata.reserve(edits.size());
                for(const auto& e:edits){writes.emplace_back(e.pos,e.type);metadata.push_back(e.meta);}
                std::vector<glm::ivec3> changed;
                chunks.set_blocks_world_batch(writes,changed,&metadata);
            };
            logic_world.piston_drop=[&](const Logic_Manager::Block_Edit& e){
                if(m_dropped_items_ptr)m_dropped_items_ptr->spawn_block_drops(e.pos,Logic_Manager::item_of(e.type),{});
            };
            // Stage all impacted bodies before writing blocks, then commit.
            logic_world.piston_entities=[&](const std::vector<Logic_Manager::Block_Edit>& edits,
                    const std::vector<Piston_Entities::Moving_Cell>& moving,glm::ivec3 motion,
                    std::function<void()>& commit){
                using namespace Piston_Entities;
                auto tx=std::make_shared<Transaction>(moving,motion,[&](glm::ivec3 p){
                    if(!logic_world.loaded(p.x,p.y,p.z))return true;
                    const auto it=std::find_if(edits.begin(),edits.end(),[&](const auto& e){return e.pos==p;});
                    const auto t=it==edits.end()?logic_world.type(p.x,p.y,p.z):it->type;
                    return t==Block_Types::Piston_Head||get_block_props(t).is_solid;
                });
                std::optional<Box> rider;
                std::function<void(Push)> move_rider;
                if(!m_spectator&&m_player_ptr&&m_player_ptr->is_alive()){
                    auto* player=m_player_ptr.get();
                    const auto box=feet_box(player->get_position(),Config::player_width*.5f,player->get_height());
                    if(m_mobs.is_riding()){
                        rider=box;move_rider=[player](Push p){player->set_position(player->get_position()+p.delta);};
                    }else tx->consider(box,[player](Push p){player->set_position(player->get_position()+p.delta);if(p.slime)player->apply_impulse(p.delta,20.f);});
                }
                if(tx->valid())m_mobs.stage_piston_entities(*tx,rider,move_rider);
                if(tx->valid()&&m_world_settings.dimension=="overworld")m_villages.stage_piston_entities(*tx);
                if(tx->valid()&&m_dropped_items_ptr)m_dropped_items_ptr->stage_piston_entities(*tx);
                if(!tx->valid())return false;
                commit=[tx]{tx->commit();};return true;
            };
            std::optional<Dropped_Item_Manager::Hopper_Index> hopper_index;
            logic_world.update_hoppers=[&](const std::function<bool(glm::ivec3)>& powered){
                chunks.update_hoppers(powered,[&](glm::ivec3 p,Block_Entity& entity){
                    if(!hopper_index)hopper_index=m_dropped_items_ptr->hopper_index();
                    return m_dropped_items_ptr->collect_hopper(p,entity,*hopper_index);
                });
            };
            logic_world.daylight_signal=[&](glm::ivec3 p,bool inverse){
                const int sky=m_world_settings.dimension=="overworld"?chunks.get_packed_light_world(p.x,p.y,p.z)>>4:0;
                const float elevation=std::sin(6.28318530718f*m_day_night_cycle.get_normalized_time());
                const float dark=11.f*(1.f-std::clamp((elevation+.15f)/.3f,0.f,1.f));
                return Copper_Automation::daylight(sky,dark,elevation,inverse);
            };
            logic_world.fire_actuator=[&](glm::ivec3 p,Block_Types t,uint8_t meta){
                auto* e=chunks.get_block_entity(p.x,p.y,p.z);
                if(!e||e->type!=block_entity_type_for(t))return;
                std::array<size_t,9> choices{};size_t count=0;
                for(size_t i=0;i<e->slots.size()&&i<choices.size();++i)if(!e->slots[i].is_empty())choices[count++]=i;
                if(!count){m_audio.play(Audio::Sound::Click,glm::vec3(p)+glm::vec3(.5f),.4f,1);return;}
                static thread_local std::mt19937 rng(std::random_device{}());
                auto& stack=e->slots[choices[std::uniform_int_distribution<size_t>(0,count-1)(rng)]];
                const auto d=Copper_Automation::direction(meta),target=p+d;
                if(!logic_world.loaded(target.x,target.y,target.z))return;
                const auto target_type=chunks.get_block_world(target.x,target.y,target.z);
                if(t==Block_Types::Copper_Dropper&&block_entity_type_for(target_type)!=Block_Entity_Type::None){
                    auto* dest=chunks.get_block_entity(target.x,target.y,target.z);
                    if(!dest||dest->type!=block_entity_type_for(target_type))return;
                    bool moved=false;
                    if(Hopper::storage(dest->type)){
                        moved=Hopper::insert_one(stack,*dest,0,dest->slots.size());
                        if(!moved&&dest->type==Block_Entity_Type::Chest&&dest->has_pair()){
                            const auto q=target+glm::ivec3(dest->paired_dx,0,dest->paired_dz);
                            if(logic_world.loaded(q.x,q.y,q.z))if(auto* pair=chunks.get_block_entity(q.x,q.y,q.z);pair&&pair->type==dest->type&&pair->paired_dx==-dest->paired_dx&&pair->paired_dz==-dest->paired_dz)moved=Hopper::insert_one(stack,*pair,0,pair->slots.size());
                        }
                    }else if(dest->type==Block_Entity_Type::Furnace){
                        const auto& recipes=Smelting_Registry::get_instance();
                        if(d.y==-1&&recipes.find(stack.type))moved=Hopper::insert_one(stack,*dest,0,1);
                        else if(d.y==0&&recipes.get_fuel_time(stack.type)>0.f)moved=Hopper::insert_one(stack,*dest,1,2);
                    }
                    if(moved)m_audio.play(Audio::Sound::Click,glm::vec3(p)+glm::vec3(.5f),.6f,1);
                    return; // A full or incompatible container never consumes or ejects the item.
                }
                if(m_dropped_items_ptr->size()>=Config::dropped_item_max_count)return;
                if(get_block_props(target_type).is_solid)return; // safe obstruction fallback, not a complete Java ejection model
                auto one=stack;one.count=1;
                const glm::vec3 direction(d),origin=glm::vec3(p)+glm::vec3(.5f)+direction*.72f-glm::vec3(0,.125f,0);
                const bool projectile=t==Block_Types::Copper_Dispenser&&(one.type==Block_Types::Arrow||one.type==Block_Types::Snowball||is_potion(one.type));
                if(projectile){if(!m_dropped_items_ptr->spawn_thrown(one,origin,direction*(one.type==Block_Types::Arrow?24.f:16.f),false,one.type==Block_Types::Arrow?4.f:1.f,true))return;}
                else m_dropped_items_ptr->spawn(one,origin,direction*2.f+glm::vec3(0,.2f,0),.5f);
                if(--stack.count<=0)stack={};
                m_audio.play(Audio::Sound::Click,glm::vec3(p)+glm::vec3(.5f),.6f,1);
            };
            m_logic.step(logic_world);
        }
        { // Spread the 25^3 discovery scan instead of stalling a single game tick.
            OC_ZONE("Tick::copper_logic discovery slice");
            if(m_logic_scan_timer==0)m_logic_scan_center=glm::ivec3(glm::floor(m_player_ptr->get_position()));
            if(m_logic_scan_timer<13){
                const int y=-12+static_cast<int>(m_logic_scan_timer)*2;
                m_logic.discover_slice(logic_world,m_logic_scan_center,12,y,std::min(y+1,12));
            }
            m_logic_scan_timer=(m_logic_scan_timer+1)%20;
        }
        for (const glm::ivec3& pos : m_logic.take_changed()) {
            const auto audio_delta=glm::vec3(pos)-m_camera_ptr->get_position();
            if(m_audio.available()&&m_audio.volume()>0.f&&glm::dot(audio_delta,audio_delta)<48.f*48.f){
                glm::ivec3 local;if(auto* c=audio_chunk(*m_chunk_manager_ptr,pos,local)){
                    auto type=c->get_block(local.x,local.y,local.z);
                    if(type==Block_Types::Piston||type==Block_Types::Sticky_Piston)m_audio.play(Audio::Sound::Piston,glm::vec3(pos)+glm::vec3(.5f),.75f,2);
                }
            }
            invalidate_block_mesh(pos.x, pos.y, pos.z, *m_chunk_manager_ptr, *m_renderer_ptr);
            m_falling_blocks.notify(pos); // pistons can remove the support of sand/gravel
        }
        // Динамит, на который пришёл сигнал медной логики, взрывается.
        for (const glm::ivec3& pos : m_logic.take_triggered()) {
            m_tick.events().emit(Copper_Triggered{pos});
        }
    });
    m_tick.add("falling_blocks", Phase::Simulate, 36, [this](float) {
        OC_ZONE("Tick::falling_blocks");
        const glm::ivec3 around(glm::floor(m_player_ptr->get_position()));
        auto read=[this](glm::ivec3 p)->std::optional<Falling_Blocks::Cell>{
            if(p.y<Config::world_min_y||p.y>Config::world_max_y)return {};
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(p.x,p.y,p.z);
            if(!m_chunk_manager_ptr->get_chunk(c.x,c.y,c.z))return {};
            return Falling_Blocks::Cell{m_chunk_manager_ptr->get_block_world(p.x,p.y,p.z),
                                         m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z)};
        };
        auto move=[this](glm::ivec3 from,glm::ivec3 to,Falling_Blocks::Cell top,Falling_Blocks::Cell bottom){
            // The simulation runs on the game tick thread; the chunk manager
            // marks remeshing itself and retains existing GPU COW generations.
            if(!m_chunk_manager_ptr->set_block_world(to.x,to.y,to.z,top.type,top.meta))return false;
            if(!m_chunk_manager_ptr->set_block_world(from.x,from.y,from.z,bottom.type,bottom.meta)){
                m_chunk_manager_ptr->set_block_world(to.x,to.y,to.z,bottom.type,bottom.meta);
                return false;
            }
            return true;
        };
        m_falling_blocks.tick(around,read,move);
    });
    m_tick.add("tnt", Phase::Simulate, 38, [this](float) {
        OC_ZONE("Tick::tnt");
        m_tnt.step(m_tick.current_tick(),[this](glm::ivec3 p){
            if(p.y<Config::world_min_y||p.y>Config::world_max_y)return Tnt_Queue::State::Gone;
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(p.x,p.y,p.z);
            const auto* chunk=m_chunk_manager_ptr->get_chunk(c.x,c.y,c.z);
            if(!chunk)return Tnt_Queue::State::Missing;
            const auto l=p-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
            return chunk->get_block(l.x,l.y,l.z)==Block_Types::Dynamite?Tnt_Queue::State::Ready:Tnt_Queue::State::Gone;
        },[this](glm::ivec3 p){detonate(p,4.f);},[this](glm::ivec3 p){
            // Primed TNT falls under gravity, but never loads/generates a chunk.
            // It stays an ordinary block until its fuse reaches zero.
            if((m_tick.current_tick()&1u)!=0u||p.y<=Config::world_min_y)return p;
            const glm::ivec3 below=p-glm::ivec3(0,1,0);
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(below.x,below.y,below.z);
            if(!m_chunk_manager_ptr->get_chunk(c.x,c.y,c.z))return p;
            if(m_chunk_manager_ptr->get_block_world(below.x,below.y,below.z)!=Block_Types::Air)return p;
            const uint8_t meta=m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z);
            if(!m_chunk_manager_ptr->set_block_world(below.x,below.y,below.z,Block_Types::Dynamite,meta))return p;
            if(!m_chunk_manager_ptr->set_block_world(p.x,p.y,p.z,Block_Types::Air)){
                m_chunk_manager_ptr->set_block_world(below.x,below.y,below.z,Block_Types::Air);
                return p;
            }
            m_falling_blocks.notify(p);
            return below;
        });
    });
    m_tick.add("dropped_items", Phase::Simulate, 40, [this](float dt) {
        OC_ZONE("Tick::dropped_items");
        // Подбирать предметы можно только в Survival и пока жив.
        const glm::vec3 player_pos = m_player_ptr->get_position();
        const int xp_before=m_inventory_ptr->xp_level();bool aimed_projectile=false;
        m_dropped_items_ptr->update(
            dt,
            *m_chunk_manager_ptr,
            player_pos,
            m_player_ptr->get_height(),
            (m_game_mode == Game_Mode::Survival && m_player_ptr->is_alive()) ? m_inventory_ptr.get() : nullptr,
            [this,&aimed_projectile](glm::vec3 start,glm::vec3 dir,float reach) {aimed_projectile=true;const float mob=m_mobs.aim(start,dir,reach),v=m_world_settings.dimension=="overworld"?m_villages.aim(start,dir,reach):-1.f;return mob<0.f?v:v<0.f?mob:std::min(mob,v);});

        if(m_dropped_items_ptr->take_xp_sound())m_audio.play(m_inventory_ptr->xp_level()>xp_before?Audio::Sound::LevelUp:Audio::Sound::Experience,glm::vec3(0),.65f,3,true);
        if(m_dropped_items_ptr->take_pickup_sound())m_audio.play(Audio::Sound::Pickup,glm::vec3(0),.58f,2,true);
        // Разбившиеся шарики: эффект получают мобы и игрок в радиусе разлёта.
        for (const Thrown_Hit& hit : m_dropped_items_ptr->take_thrown_hits()) m_tick.events().emit(hit);
        if(aimed_projectile){m_mobs.aim(m_camera_ptr->get_position(),m_camera_ptr->get_front());if(m_world_settings.dimension=="overworld")m_villages.aim(m_camera_ptr->get_position(),m_camera_ptr->get_front(),Config::player_attack_reach);}
    });
}

Mob_Player_View Game::mob_view() const {
    Mob_Player_View view;
    view.spawn_radius = static_cast<float>(m_render_distance * Config::chunk_size) * 2.0f / 3.0f;
    view.difficulty = m_difficulty;
    view.position = m_player_ptr->get_position();
    view.eye_height = m_player_ptr->get_eye_height();
    view.alive = m_player_ptr->is_alive();
    view.overworld = m_world_settings.dimension=="overworld";
    view.survival = m_game_mode==Game_Mode::Survival && !m_spectator;
    view.body_height = m_player_ptr->get_height();
    for(size_t i=0;i<Inventory::k_armor_count;++i) {
        const auto item=m_inventory_ptr->get_armor_slot(i);
        if(!item.is_empty()&&(item.type==Block_Types::Iron_Helmet||item.type==Block_Types::Iron_Chestplate||item.type==Block_Types::Iron_Leggings||item.type==Block_Types::Iron_Boots))++view.iron_armor_pieces;
    }
    view.sneaking = m_player_ptr->is_crouching();
    view.visibility_factor=m_player_ptr->effects().visibility_factor();
    view.forward = m_camera_ptr->get_front();
    view.velocity = m_player_ptr->get_velocity();
    view.horizontal_speed = m_player_ptr->get_horizontal_speed();
    view.night = m_day_night_cycle.get_normalized_time() >= Config::night_start_normalized;
    view.sky_brightness = m_day_night_cycle.get_sky_brightness();
    view.night_light_floor = m_day_night_cycle.get_night_light_floor();
    return view;
}

Mob_Blocked_Fn Game::mob_blocked_fn() const {
    return [this](const glm::vec3& position) {
        return m_player_ptr->check_collision(position, *m_chunk_manager_ptr);
    };
}

// Применяет результат Mobs_Update к игроку, камере, блок-взаимодействию и инвентарю.
void Game::apply_mob_result(const Mob_Result& result) {
    // Перемещение игрока — только одна из возможных частей результата мобов.
    // Урон/истощение/износ предметов не должны зависеть от set_player_position:
    // обычная атака врага возвращает только player_damage.
    if(result.hostile_explosion)detonate(*result.hostile_explosion,3.f);
    if(m_game_mode==Game_Mode::Survival&&!m_spectator&&m_dropped_items_ptr)for(const auto& shot:result.witch_throws)m_dropped_items_ptr->spawn_thrown(Item_Stack{shot.type,1},shot.origin,shot.velocity,true);
    if (result.set_player_position) {
        m_player_ptr->set_position(result.player_position);
        m_camera_ptr->set_position(result.player_position + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f));
    }
    if(m_carrier_cargo && (!m_mobs.riding_slime()||!m_mobs.ridden_cargo()))close_container();
    for(const auto& [pos,stack]:result.cargo_drops)if(m_dropped_items_ptr)m_dropped_items_ptr->spawn_from_mob(pos,stack);
    if (result.set_riding) {m_player_ptr->set_riding(result.riding);m_audio.play(Audio::Sound::Cloth,glm::vec3(0),.55f,2,true);}
    for(unsigned i=0;i<result.audio_count;++i){const auto& cue=result.audio[i];m_audio.play(cue.sound,cue.position,cue.gain,cue.priority);}
    if (result.cancel_block_actions) m_block_interaction_ptr->cancel_actions();
    if (result.consume_held_item) m_inventory_ptr->consume_selected(1);
    if (result.damage_held_tool && m_inventory_ptr->damage_selected_tool(1))m_audio.play(Audio::Sound::ToolBreak,{},.8f,3,true);
    if (result.exhaustion > 0.0f) m_player_ptr->add_exhaustion(result.exhaustion);
    for(int damage:result.jellyfish_hits)m_tick.events().emit(Jellyfish_Sting{damage});
    if (!result.player_hits.empty()) {
        for (int damage : result.player_hits) m_tick.events().emit(Combat_Damage{damage});
    } else if (result.player_damage > 0) m_tick.events().emit(Combat_Damage{result.player_damage});
}

void Game::apply_combat_damage(int raw_damage) {
    if (raw_damage <= 0 || !m_player_ptr->is_alive()) return;
    const int points = std::min(m_inventory_ptr->armor_points(), Config::armor_points_cap);
    const float reduction = static_cast<float>(points) / Config::armor_points_divisor;
    const float extra = std::min(0.80f, 0.04f*m_inventory_ptr->total_enchant_protection());
    const int damage = static_cast<int>(std::ceil(static_cast<float>(raw_damage)*(1.0f-reduction)*(1.0f-extra)));
    m_player_ptr->take_damage(std::max(damage,1));
    m_audio.play(Audio::Sound::Hurt,glm::vec3(0),.85f,4,true);
    m_inventory_ptr->damage_armor(1);
}

Player_Visual_Pose Game::current_player_pose() const {
    return {m_player_ptr->get_position(), m_player_ptr->get_eye_height()};
}

Player_Visual_Pose Game::visual_player_pose() const {
    return m_previous_player_pose.interpolate(current_player_pose(), m_tick.alpha());
}

void Game::reset_player_interpolation() {
    m_previous_player_pose = current_player_pose();
}

void Game::update_gameplay(float delta_time, bool simulation_active, bool player_actions) {
    OC_ZONE("Game::update_gameplay");
    poll_iso_capture_result();
    m_tick_player_actions = simulation_active && player_actions;
    m_input_ptr->latch_tick_input(m_tick_player_actions);
    if (m_tick_player_actions && m_input_ptr->get_movement_input().jump) m_jump_pending = true;
    if (!m_tick_player_actions || is_container_open()) {m_jump_pending=false;m_bow_charge=m_drink_progress=0.f;m_use_slot=-1;m_use_item=Block_Types::Air;}
    if (!simulation_active) {
        if(m_audio_active)reset_audio_world();
        m_audio.beginTick();
        m_tick.pause();
        reset_player_interpolation();
        m_chunk_manager_ptr->collect_finished_chunks();
        m_chunk_manager_ptr->collect_finished_mesh_jobs();
        return;
    }
    m_audio_active=true;
    m_audio.setWorldProbe(this,[](void* self,glm::ivec3 cell)->int{
        auto& game=*static_cast<Game*>(self);if(!game.m_chunk_manager_ptr)return -1;
        glm::ivec3 local;auto* c=audio_chunk(*game.m_chunk_manager_ptr,cell,local);
        if(!c)return -1;const auto& props=get_block_props(c->get_block(local.x,local.y,local.z));
        return props.is_solid?1:0;
    });
    m_audio.listener(m_camera_ptr->get_position(),m_camera_ptr->get_front(),m_camera_ptr->get_up());
    m_tick.run_frame(m_sim_frame_delta);
    m_player_model.ensure_loaded();
    const auto front = m_camera_ptr->get_front();
    m_player_model.update(delta_time, visual_player_pose().feet, glm::degrees(std::atan2(front.x, front.z)),
                          m_player_ptr->get_horizontal_speed() > 0.3f);
    m_camera_ptr->set_position(m_player_ptr->get_position() + glm::vec3(0, m_player_ptr->get_eye_height(), 0));
    m_audio.listener(m_camera_ptr->get_position(),m_camera_ptr->get_front(),m_camera_ptr->get_up());
    const auto player_pos = m_player_ptr->get_position();
    m_chunk_manager_ptr->update_player_position(player_pos.x, player_pos.y, player_pos.z);
    for (const glm::ivec3& position : m_chunk_manager_ptr->take_unloaded_chunk_positions()) {
        m_renderer_ptr->invalidate_chunk_cache(position);
        m_vulkan_chunk_feed.chunkUnloaded({(m_world_generator?static_cast<int32_t>(m_world_generator->get_dimension_id()):0), position.x, position.y, position.z});
    }
}

void Game::reset_audio_world(){
    m_audio.reset();m_audio.setWorldProbe(nullptr,nullptr);m_audio_enclosure=0.f;m_audio_eat_timer=0.f;m_audio_selected=-1;m_audio_active=false;m_audio_pose_valid=false;m_audio_step=0.f;
    m_audio_ambient_timer=0.f;m_audio_mob_timer=0.f;m_audio_sequence=m_audio_mob_sequence=0;m_audio_surf_timer=0.f;m_audio_surf=0.f;m_audio_mining_timer=0.f;
}
void Game::tick_audio(float dt){
    if(!m_audio.available()||m_audio.volume()<=0.f)return;
    m_audio_active=true;
    using S=Audio::Sound;
    auto p=m_player_ptr->get_position();auto eye=m_camera_ptr->get_position();
    bool wet=m_player_ptr->is_in_liquid(),ground=m_player_ptr->is_on_ground();
    glm::vec3 d=p-m_audio_position;float distance=glm::length(glm::vec2(d.x,d.z));
    bool continuity=m_audio_pose_valid&&glm::dot(d,d)<16.f;
    if(continuity && wet!=m_audio_wet)m_audio.play(S::Splash,p,.85f,3);
    if(continuity && m_audio_ground && !ground && !wet && !m_player_ptr->is_flying() && d.y>.04f)m_audio.play(S::Jump,p,.35f,1);
    if(continuity && ground&&!m_audio_ground&&!wet&&!m_player_ptr->is_flying()){
        glm::ivec3 local,cell=glm::ivec3(glm::floor(p-glm::vec3(0,.12f,0)));
        if(auto* c=audio_chunk(*m_chunk_manager_ptr,cell,local))m_audio.play(audio_material(c->get_block(local.x,local.y,local.z)),p,.65f,2);
    }
    if(continuity && (ground||wet||m_player_ptr->is_riding())&&!m_player_ptr->is_flying()&&distance>.01f){
        m_audio_step+=distance;
        const float stride=m_player_ptr->is_riding()?1.8f:wet?1.4f:m_player_ptr->is_crouching()?1.15f:1.65f;
        if(m_audio_step>=stride){m_audio_step=std::fmod(m_audio_step,stride);glm::ivec3 local,cell=glm::ivec3(glm::floor(p-glm::vec3(0,.12f,0)));
            if(m_player_ptr->is_riding())m_audio.play(m_mobs.riding_slime()?S::SlimeJelly:S::Hoof,p-glm::vec3(0,1,0),.40f,1);
            else if(wet)m_audio.play(S::Splash,p,.40f,1);
            else if(auto* c=audio_chunk(*m_chunk_manager_ptr,cell,local)){auto type=c->get_block(local.x,local.y,local.z);if(type!=Block_Types::Air)m_audio.play(audio_material(type),p,m_player_ptr->is_crouching()?.23f:.53f,1);}}
    }else m_audio_step=0.f;
    m_audio_position=p;m_audio_ground=ground;m_audio_wet=wet;m_audio_pose_valid=true;
    // A single resident sky probe controls outdoor ambience, independent of frame rate.
    glm::ivec3 local,cell=glm::ivec3(glm::floor(eye));
    auto* c=audio_chunk(*m_chunk_manager_ptr,cell,local);
    float open=c?float(c->get_sky_light(local.x,local.y,local.z))/15.f:0.f;
    bool overworld=m_world_settings.dimension=="overworld";
    bool underwater=m_player_ptr->is_head_underwater()&&c&&c->get_block(local.x,local.y,local.z)==Block_Types::Water;
    float rain=overworld&&m_weather.get_weather()==Weather::Rain?open:0.f;
    // At most 12 extra resident reads every 20 ticks. No terrain generation.
    m_audio_surf_timer-=dt;
    if(m_audio_surf_timer<=0.f){m_audio_surf_timer=1.f;unsigned water=0;
        if(overworld&&open>.4f&&!underwater){
            const glm::ivec3 feet=glm::ivec3(glm::floor(p));
            constexpr int offsets[4][2]={{5,0},{-5,0},{0,5},{0,-5}};
            for(auto& off:offsets)for(int y=0;y>=-2;--y){glm::ivec3 q=feet+glm::ivec3(off[0],y,off[1]),l;
                if(auto* ch=audio_chunk(*m_chunk_manager_ptr,q,l);ch&&ch->get_block(l.x,l.y,l.z)==Block_Types::Water){++water;break;}}
        }
        m_audio_surf=std::min(1.f,float(water)*.35f);
        // Six short, bounded resident probes estimate enclosure. Missing pages
        // do not count as walls. No spatial search or chunk creation.
        constexpr glm::ivec3 dirs[]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        float walls=0.f;
        for(auto dir:dirs)for(int n=1;n<=12;++n){glm::ivec3 q=cell+dir*n,l;auto* ch=audio_chunk(*m_chunk_manager_ptr,q,l);if(!ch)break;
            if(get_block_props(ch->get_block(l.x,l.y,l.z)).is_solid){walls+=.5f+.5f*float(n)/12.f;break;}}
        m_audio_enclosure=std::clamp(walls/6.f*(1.f-open),0.f,1.f);

    }
    m_audio.acoustics(underwater,m_audio_enclosure,dt);
    m_audio.ambience(dt,overworld?open:.12f,rain,underwater?1.f:0.f,m_audio_surf,overworld?(.35f+.65f*open)*(1.f-.65f*rain):0.f);
    int selected=m_inventory_ptr->get_selected_index();if(m_audio_selected>=0&&selected!=m_audio_selected)m_audio.play(S::Switch,glm::vec3(0),.30f,1,true);m_audio_selected=selected;
    m_audio_ambient_timer-=dt;m_audio_mob_timer-=dt;
    if(m_audio_ambient_timer<=0.f){m_audio_ambient_timer=3.5f+float(m_audio_sequence%5)*.6f;
        if(overworld&&open>.75f&&!underwater&&rain<.5f){float a=float(++m_audio_sequence)*2.399963f;glm::vec3 pos=p+glm::vec3(std::cos(a)*13.f,3.f,std::sin(a)*13.f);
            m_audio.play(m_day_night_cycle.get_sky_brightness()>.35f?S::Bird:S::Cricket,pos,.42f,0);}}
    if(m_audio_mob_timer<=0.f){m_audio_mob_timer=1.25f;m_mobs.ambient_sound(m_audio,eye,m_audio_mob_sequence++);}
}

void Game::tick_player_physics(float delta_time) {
    const int health_before=m_player_ptr->get_health();
    auto move = m_tick_player_actions && !is_container_open() && !m_mobs.is_riding()
        ? m_input_ptr->get_movement_input() : Input_Manager::Move_Input{};
    if (m_tick_player_actions && !m_mobs.is_riding()) move.jump = move.jump || m_jump_pending;
    m_jump_pending = false;
    m_player_ptr->set_movement_input(move, m_camera_ptr->get_front(), m_camera_ptr->get_right());
    if (!m_tick_player_actions || is_container_open()) m_mobs.clear_ride_input();
    // Boot enchantment must be sampled before physics processes landing damage.
    m_player_ptr->set_feather_falling_level(m_inventory_ptr->get_armor_slot(3).enchant_feather_falling);
    if (m_dimension_landing) {
        const glm::vec3 landing = m_player_ptr->get_position();
        const int cx = static_cast<int>(std::floor(landing.x / Config::chunk_size));
        const int cy = static_cast<int>(std::floor((landing.y - 2.0f) / Config::chunk_height));
        const int cz = static_cast<int>(std::floor(landing.z / Config::chunk_size));
        // Do not simulate gravity against absent chunks on the first arrival frames.
        if (m_chunk_manager_ptr->get_chunk(cx, cy, cz)) m_dimension_landing = false;
        else m_player_ptr->reset_velocity();
    }
    const bool was_grounded=m_player_ptr->is_on_ground();
    if (!m_dimension_landing) {
        OC_ZONE("Gameplay::player update");
        constexpr int substeps = 3;
        for (int i=0; i<substeps; ++i) {
            m_player_ptr->set_movement_input(move, m_camera_ptr->get_front(), m_camera_ptr->get_right());
            m_player_ptr->update(delta_time / substeps, *m_chunk_manager_ptr);
            if (!m_player_ptr->is_alive()) break;
        }
    }

    // Топтание только после настоящего прыжка/падения. Обычный шаг, полёт Creative,
    // крадущийся игрок и перенос между измерениями грядки не повреждают.
    if (!m_dimension_landing && m_game_mode==Game_Mode::Survival && !m_spectator && !m_mobs.is_riding() && m_crops_ptr) {
        const bool grounded=m_player_ptr->is_on_ground();
        if (!grounded) m_farming_air_seconds=std::min(60.f,m_farming_air_seconds+delta_time);
        else {
            if (!was_grounded && m_farming_air_seconds>=.18f && !m_player_ptr->is_crouching()) {
                const glm::vec3 feet=m_player_ptr->get_position();
                const glm::ivec3 soil(glm::floor(feet-glm::vec3(0,.05f,0)));
                const glm::ivec3 plant=soil+glm::ivec3(0,1,0);
                const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(plant.x,plant.y,plant.z);
                const Block_Types crop=m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z)
                    ?m_chunk_manager_ptr->get_block_world(plant.x,plant.y,plant.z):Block_Types::Air;
                std::vector<glm::ivec3> changed;
                if (m_crops_ptr->trample(soil,*m_chunk_manager_ptr,changed)) {
                    for (const auto& p:changed) invalidate_block_mesh(p.x,p.y,p.z,*m_chunk_manager_ptr,*m_renderer_ptr);
                    if (Crop_Manager::is_crop_block(crop) && m_dropped_items_ptr) handle_crop_harvest(plant,crop);
                }
            }
            m_farming_air_seconds=0.f;
        }
    } else m_farming_air_seconds=0.f;
    if(m_player_ptr->get_health()<health_before)m_audio.play(Audio::Sound::Hurt,glm::vec3(0),.75f,4,true);
    // Survival: смерть -> телепорт обратно на изначальную точку спавна с полным здоровьем.
    if (m_game_mode == Game_Mode::Survival && !m_player_ptr->is_alive()) {
        m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);
        m_minimap.add_waypoint(m_player_ptr->get_position(),true);
        m_player_ptr->respawn(m_spawn_position);
        reset_audio_world();
        m_audio.play(Audio::Sound::Death,glm::vec3(0),.8f,4,true);
        reset_player_interpolation();
        m_block_interaction_ptr->cancel_actions();
    }
    // Horse physics and seat updates share the fixed world step.
    apply_mob_result(m_mobs.update_frame(delta_time, mob_view(), mob_blocked_fn(), *m_chunk_manager_ptr));

    m_camera_ptr->set_position(
        m_player_ptr->get_position() + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f)
    );

 }

void Game::tick_player_actions(float delta_time) {
    const glm::vec3 eye = m_camera_ptr->get_position();
    if(unsigned drop=m_input_ptr->tick_drop_request();drop && !m_spectator && m_player_ptr->is_alive()) {
        auto stack=m_inventory_ptr->take_panel_stack(Inventory::k_panel_hotbar_start+size_t(m_inventory_ptr->get_selected_index()),drop==2);
        if(!stack.is_empty()) {
            const auto front=m_camera_ptr->get_front();
            m_dropped_items_ptr->spawn(stack,eye,front*5.f+glm::vec3(0,1.f,0),1.5f);
            m_audio.play(Audio::Sound::Drop,{},.6f,2,true);
        }
    }
    using B=Block_Types;
    const B held=m_inventory_ptr->get_selected_block();
    const bool holding_projectile=is_potion(held)||held==B::Bow||held==B::Snowball||held==B::Rift_Crystal;
    const bool usable=m_player_ptr->is_alive()&&!m_spectator;
    const int slot=m_inventory_ptr->get_selected_index();
    const bool pressed=m_input_ptr->is_mouse_button_pressed(1), down=m_input_ptr->is_mouse_button_held(1);
    if(!usable||slot!=m_use_slot||held!=m_use_item){m_bow_charge=m_drink_progress=0.f;m_use_slot=-1;m_use_item=B::Air;}
    if(usable&&pressed&&(held==B::Bow||is_drinkable(held))){m_use_slot=slot;m_use_item=held;}
    bool release_bow=false;float bow_power=0.f;
    if(held==B::Bow&&m_use_item==held){
        if(down)m_bow_charge=std::min(1.f,m_bow_charge+delta_time);
        else {bow_power=m_bow_charge;release_bow=bow_power>=.15f;m_bow_charge=0;m_use_item=B::Air;m_use_slot=-1;}
    }
    if(is_drinkable(held)&&m_use_item==held){
        if(!down){m_drink_progress=0;m_use_item=B::Air;m_use_slot=-1;}
        else if((m_drink_progress+=delta_time)>=.8f){
            if(auto info=potion_of(held)){m_player_ptr->effects().apply(info->effect,info->duration,info->amplifier);
                if(m_game_mode==Game_Mode::Survival)m_inventory_ptr->consume_selected(1);
                m_audio.play(Audio::Sound::Swallow,{},.8f,2,true);}
            m_drink_progress=0;m_use_item=B::Air;m_use_slot=-1;
        }
    }
    if(holding_projectile&&usable&&(held==B::Bow?release_bow:(!is_drinkable(held)&&pressed))){
        m_block_interaction_ptr->cancel_actions();
        if(m_tick.current_tick()<m_next_projectile_tick||(held==B::Rift_Crystal&&m_mobs.is_riding()))return;
        const bool survival=m_game_mode==Game_Mode::Survival;
        if(held==B::Bow&&survival&&!m_inventory_ptr->has_resource(B::Arrow))return;
        const B shot=held==B::Bow?B::Arrow:held;
        const float speed=held==B::Bow?30.f*bow_power:held==B::Snowball?18.f:held==B::Rift_Crystal?20.f:Config::potion_throw_speed;
        const auto front=m_camera_ptr->get_front();
        if(m_dropped_items_ptr->spawn_thrown({shot,1},eye,front*speed+glm::vec3(0,held==B::Bow?0.f:1.5f,0),false,held==B::Bow?std::max(1.f,6.f*bow_power):0.f)){
            m_next_projectile_tick=m_tick.current_tick()+(held==B::Bow?10:5);
            if(survival){if(held==B::Bow){m_inventory_ptr->remove_resource(B::Arrow,1);if(m_inventory_ptr->damage_selected_tool(1))m_audio.play(Audio::Sound::ToolBreak,{},.8f,3,true);}else m_inventory_ptr->consume_selected(1);}
            m_audio.play(Audio::Sound::Throw,eye,.8f,2);
        }
        return;
    }
    if(usable&&(held==B::Bow||is_drinkable(held))&&(down||pressed)){m_block_interaction_ptr->cancel_actions();return;}
    m_block_interaction_ptr->set_place_block(m_inventory_ptr->get_selected_block());
    // Ближайшее животное на луче взгляда (логика — в Mobs_Update::aim).
    const float mob_distance = m_mobs.aim(eye,m_camera_ptr->get_front());
    const float villager_distance = m_world_settings.dimension == "overworld"
        ? m_villages.aim(eye,m_camera_ptr->get_front(),Config::player_attack_reach) : -1.0f;
    const bool village_target = villager_distance>=0 &&
        (mob_distance<0 || villager_distance<=mob_distance);
    const float entity_distance = village_target ? villager_distance : mob_distance;

    const int food_before=m_player_ptr->get_food_level();
    { OC_ZONE("Gameplay::block interaction"); m_block_interaction_ptr->update(
        delta_time,
        eye,
        m_camera_ptr->get_front(),
        *m_input_ptr,
        *m_player_ptr,
        *m_chunk_manager_ptr,
        *m_renderer_ptr,
        *m_inventory_ptr,
        entity_distance
    ); }
    if (auto compost=m_block_interaction_ptr->take_compost_drop();compost && m_dropped_items_ptr) {
        m_dropped_items_ptr->spawn_from_mob(glm::vec3(*compost)+glm::vec3(.5f,.35f,.5f),
                                            Item_Stack{Block_Types::Bone_Meal,1});
    }

    if(auto e=m_block_interaction_ptr->take_sound_event();e){
        m_falling_blocks.notify(e->position);
        if(m_audio.available()){
            auto cue=audio_material(e->type);if(e->toggle){const auto& name=get_block_props(e->type).name;cue=(name.find("Door")!=std::string::npos||name.find("Trapdoor")!=std::string::npos)?Audio::Sound::Door:Audio::Sound::Switch;}
            m_audio.play(cue,glm::vec3(e->position)+glm::vec3(.5f),.8f,2);
        }
    }
    if(auto bed=m_block_interaction_ptr->take_bed_sleep_request();bed){
        const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(bed->x,bed->y,bed->z);
        if(!m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z))return;
        const auto type=m_chunk_manager_ptr->get_block_world(bed->x,bed->y,bed->z);
        const auto meta=m_chunk_manager_ptr->get_block_meta_world(bed->x,bed->y,bed->z);
        const auto other=Bed_Mechanics::companion(*bed,meta);
        const auto oc=m_chunk_manager_ptr->get_chunk_coords_for_world(other.x,other.y,other.z);
        if(!Bed_Mechanics::is_bed(type)||!m_chunk_manager_ptr->is_chunk_loaded(oc.x,oc.y,oc.z)||
           m_chunk_manager_ptr->get_block_world(other.x,other.y,other.z)!=type||
           !Bed_Mechanics::paired(meta,m_chunk_manager_ptr->get_block_meta_world(other.x,other.y,other.z))){
            push_chat_message(tr("bed.incomplete"));
        }else if(m_world_settings.dimension!="overworld" || m_day_night_cycle.is_frozen()){
            push_chat_message(tr("bed.overworld_only"));
        }else if(m_day_night_cycle.get_normalized_time()<0.50f){
            push_chat_message(tr("bed.night_only"));
        }else{
            // One atomic game-tick transition: advances the lunar/solar phases
            // and skips the remaining night without simulating hours of world ticks.
            m_day_night_cycle.set_day_count(m_day_night_cycle.get_day_count()+1);
            m_day_night_cycle.set_normalized_time(0.02f);
            m_world_settings.day_count=m_day_night_cycle.get_day_count();
            m_world_settings.day_time=m_day_night_cycle.get_normalized_time();
            m_audio.play(Audio::Sound::Click,glm::vec3(*bed)+glm::vec3(.5f),.65f,2);
            push_chat_message(tr("bed.good_morning"));
        }
    }
    if(m_player_ptr->get_food_level()>food_before)m_audio.play(Audio::Sound::Swallow,glm::vec3(0),.7f,2,true);
    if(m_block_interaction_ptr->get_eat_progress()>0.f){m_audio_eat_timer-=delta_time;if(m_audio_eat_timer<=0.f){m_audio.play(Audio::Sound::Eat,glm::vec3(0),.6f,2,true);m_audio_eat_timer=.28f;}}else m_audio_eat_timer=0.f;
    if(m_audio.available()&&m_block_interaction_ptr->get_break_progress()>0.f){
        m_audio_mining_timer-=delta_time;
        if(m_audio_mining_timer<=0.f){const auto& hit=m_block_interaction_ptr->get_current_hit();
            if(hit.hit)m_audio.play(audio_material(hit.block_type),glm::vec3(hit.block_x,hit.block_y,hit.block_z)+glm::vec3(.5f),.32f,1);
            m_audio_mining_timer=.25f;}
    }else m_audio_mining_timer=0.f;

    // Survival-compatible manual portal activation (commands remain debug shortcuts).
    // The interaction code ignores items as placeable blocks, so these clicks do not
    // interfere with ordinary block placing or portal raycast physics.
    const Block_Types portal_item = m_inventory_ptr->get_selected_block();
    if (m_input_ptr->is_mouse_button_pressed(1) && m_player_ptr->is_alive() && !m_spectator &&
        !m_block_interaction_ptr->is_entity_targeted()) {
        if (Portal_Ignition::is_ignition_item(portal_item)) {
            const Raycast_Hit hit = Raycast::cast(eye, m_camera_ptr->get_front(), 6.0f,
                                                 *m_chunk_manager_ptr);
            const bool portal_lit = hit.hit && hit.block_type == Block_Types::Obsidian &&
                ignite_targeted_nether_portal({hit.block_x,hit.block_y,hit.block_z},
                                             {hit.place_x,hit.place_y,hit.place_z});
            bool fire_lit = false;
            if (hit.hit && hit.block_type == Block_Types::Dynamite) {
                fire_lit=m_tnt.arm({hit.block_x,hit.block_y,hit.block_z},m_tick.current_tick(),20);
            } else if (!portal_lit && hit.hit && hit.block_type != Block_Types::Fire) {
                fire_lit = m_fire.ignite(glm::ivec3(hit.place_x, hit.place_y, hit.place_z),
                                         *m_chunk_manager_ptr);
            }
            if(portal_lit||fire_lit)m_audio.play(portal_lit?Audio::Sound::Portal:Audio::Sound::Ignite,glm::vec3(hit.place_x,hit.place_y,hit.place_z)+glm::vec3(.5f),.8f,3);
            if ((portal_lit || fire_lit) && m_game_mode == Game_Mode::Survival)
                m_inventory_ptr->damage_selected_tool(1);
        } else if (portal_item == Block_Types::Eye_Of_Ender) {
            const Raycast_Hit hit = Raycast::cast(eye, m_camera_ptr->get_front(), 6.0f,
                                                 *m_chunk_manager_ptr);
            if (hit.hit && hit.block_type == Block_Types::End_Portal_Frame &&
                insert_ender_eye(glm::ivec3(hit.block_x, hit.block_y, hit.block_z))) {
                m_audio.play(Audio::Sound::Portal,glm::vec3(hit.block_x,hit.block_y,hit.block_z),.7f,3);
                if (m_game_mode == Game_Mode::Survival) m_inventory_ptr->consume_selected(1);
            }
        }
    }

    // Spawn eggs work on the targeted ground/adjacent block, without placing an item block.
    const Block_Types held_egg = m_inventory_ptr->get_selected_block();
    const bool holding_egg = Mobs_Update::is_spawn_egg(held_egg);
    if (holding_egg && m_input_ptr->is_mouse_button_pressed(1) && m_player_ptr->is_alive()) {
        const glm::vec3 front = m_camera_ptr->get_front();
        const Raycast_Hit hit = Raycast::cast(eye, front, 6.0f, *m_chunk_manager_ptr);
        const glm::vec3 location = hit.hit
            ? glm::vec3(static_cast<float>(hit.place_x) + .5f, static_cast<float>(hit.place_y),
                        static_cast<float>(hit.place_z) + .5f)
            : eye + front * 3.0f;
        const glm::ivec3 cell = glm::ivec3(glm::floor(location));
        const bool space_clear = !get_block_props(m_chunk_manager_ptr->get_block_world(cell.x, cell.y, cell.z)).is_solid &&
            !get_block_props(m_chunk_manager_ptr->get_block_world(cell.x, cell.y + 1, cell.z)).is_solid;
        if (space_clear && m_mobs.spawn_from_egg(held_egg, location, *m_chunk_manager_ptr)) {
            if (m_game_mode == Game_Mode::Survival) m_inventory_ptr->consume_selected(1);
            m_audio.play(Audio::Sound::Enchant,location,.65f,2);
            push_chat_message("Spawned: " + get_block_props(held_egg).name);
        }
    }

    handle_tool_impulse(delta_time);

    // Взаимодействие с животными: кормление, посадка, удар. Логика — в Mobs_Update::interact. /
    Mob_Interact_Input mob_input;
    mob_input.delta_time = delta_time;
    mob_input.eye = eye;
    mob_input.look_dir = m_camera_ptr->get_front();
    mob_input.block_targets_entity = m_block_interaction_ptr->is_entity_targeted();
    mob_input.right_click = m_input_ptr->is_mouse_button_pressed(1) && !holding_projectile && !holding_egg && !Portal_Ignition::is_ignition_item(portal_item) && portal_item!=Block_Types::Eye_Of_Ender;
    mob_input.left_click = m_input_ptr->is_mouse_button_pressed(0) && m_tick.current_tick() >= m_player_next_attack_tick;
    mob_input.survival = m_game_mode == Game_Mode::Survival;
    mob_input.held_block = m_inventory_ptr->get_selected_block();
    mob_input.held_stack = m_inventory_ptr->get_selected_stack();
    mob_input.player = mob_view();
    mob_input.blocked = mob_blocked_fn();
    mob_input.chat = [this](const std::string& text) { push_chat_message(text); };
    if (mob_input.left_click && mob_input.block_targets_entity && entity_distance >= 0) {
        const auto& props = get_block_props(mob_input.held_block);
        const double seconds = village_target ? 0.55 :
            (mob_input.survival && props.attack_damage > 0 && props.attack_cooldown >= 0 ? props.attack_cooldown : Config::player_attack_cooldown);
        if(village_target)m_audio.play(Audio::Sound::Hit,eye+m_camera_ptr->get_front()*entity_distance,.65f,3);
        m_player_next_attack_tick = m_tick.current_tick() + std::max(1u, Tick::cooldown_ticks(seconds));
    }
    if(village_target && mob_input.block_targets_entity) {
        std::string feedback;
        const bool used=m_villages.interact(mob_input.right_click,mob_input.left_click,
            mob_input.player.position,mob_input.held_stack,mob_input.survival,feedback);
        if(used) {
            m_block_interaction_ptr->cancel_actions();
            if(!feedback.empty())push_chat_message(feedback);
        }
    } else apply_mob_result(m_mobs.interact(mob_input,*m_dropped_items_ptr));

    // Сломанные блоки -> выпавшие предметы (содержимое контейнеров снято ещё до удаления блока).
    for (const Broken_Block_Event& event : m_block_interaction_ptr->take_broken_blocks()) m_tick.events().emit(event);

    // Медная логика: ПКМ по рычагу/кнопке/повторителю и только что поставленный узел.
    if (auto touched = m_block_interaction_ptr->take_copper_logic_interact()) {
        m_tick.events().emit(Copper_Interact{*touched});
    }
    if (auto placed = m_block_interaction_ptr->take_copper_logic_placed()) {
        m_tick.events().emit(Copper_Placed{*placed});
    }

    if (m_block_interaction_ptr->has_container_open_request()) {
        const glm::ivec3 pos = m_block_interaction_ptr->consume_container_open_request();
        if (Block_Entity* entity = m_chunk_manager_ptr->get_block_entity(pos.x, pos.y, pos.z)) {
            m_block_interaction_ptr->cancel_actions();
            m_container_session.open(*entity);
            m_audio.play(entity->type==Block_Entity_Type::Chest?Audio::Sound::Chest:Audio::Sound::Click,glm::vec3(pos)+glm::vec3(.5f),.75f,2);
            m_open_container_pos = pos;
            m_open_container_paired = m_chunk_manager_ptr->get_paired_block_entity(pos.x, pos.y, pos.z);
        }
    }
}

void Game::handle_broken_block(const Broken_Block_Event& event) {
        m_falling_blocks.notify(event.position);
        if(event.type==Block_Types::Dynamite)m_tnt.cancel(event.position);
        if(m_audio.available()){const auto p=glm::vec3(event.position)+glm::vec3(.5f);m_audio.play(audio_material(event.type),p,.95f,2);m_audio.play(Audio::Sound::BlockCrack,p,.28f,1);}
        if (Crop_Manager::is_crop_block(event.type)) {
            if (m_crops_ptr) m_crops_ptr->remove(event.position);
            if (event.allow_drops) handle_crop_harvest(event.position, event.type);
            return;
        }
        if (Sapling_Manager::is_sapling(event.type) && m_saplings_ptr) {
            m_saplings_ptr->remove(event.position);
        }
        if (event.allow_drops && Game_Leaf_Sapling(event.type) != Block_Types::Air) {
            handle_leaf_drops(event.position, event.type);
        }
        // Creative удаляет блоки без предметов; Survival учитывает пригодность инструмента
        // и стандартное содержимое контейнеров.
        if (event.allow_drops) {
            m_dropped_items_ptr->spawn_block_drops(event.position,
                                                   event.harvested ? event.type : Block_Types::Air,
                                                   event.container_contents);
            // Fortune increases mineral yield without duplicating the base drop.
            if (event.harvested && event.fortune_level>0 &&
                (event.type==Block_Types::Lapis_Ore || event.type==Block_Types::Coal_Ore ||
                 event.type==Block_Types::Diamond_Ore)) {
                static std::mt19937 fortune_rng(0xD1A0u);
                const int extra=std::uniform_int_distribution<int>(0,event.fortune_level)(fortune_rng);
                if (extra>0) {
                    const Block_Properties& ore=get_block_props(event.type);
                    if (ore.drop_id>0) m_dropped_items_ptr->spawn_from_mob(
                        glm::vec3(event.position)+glm::vec3(0.5f,0.0f,0.5f),
                        Item_Stack{static_cast<Block_Types>(ore.drop_id),extra});
                }
            }
            if (event.harvested && (event.type==Block_Types::Lapis_Ore ||
                event.type==Block_Types::Coal_Ore || event.type==Block_Types::Diamond_Ore)) {
                m_dropped_items_ptr->spawn_experience(glm::vec3(event.position)+glm::vec3(0.5f,0.0f,0.5f),
                    event.type==Block_Types::Diamond_Ore ? 5 : 2);
            }
        }
        // Медная логика: узлы без опоры удаляются в обоих режимах, но в Creative не дропаются.
        auto logic_world = make_chunk_world(*m_chunk_manager_ptr);
        for (const glm::ivec3& node : Logic_Manager::nodes_without_support(logic_world, event.position)) {
            const Block_Types type = logic_world.type(node.x, node.y, node.z);
            set_block_at(node.x, node.y, node.z, Block_Types::Air);
            invalidate_block_mesh(node.x, node.y, node.z, *m_chunk_manager_ptr, *m_renderer_ptr);
            if (event.allow_drops) {
                m_dropped_items_ptr->spawn_block_drops(node, Logic_Manager::item_of(type), {});
            }
        }
    
}

// Инструмент с "impulse_speed" в blocks.json: ПКМ разгоняет игрока в сторону взгляда и тратит прочность.
void Game::handle_tool_impulse(float delta_time) {
    if (!m_input_ptr->is_mouse_button_pressed(1)) return;   // edge: только момент нажатия
    if (m_game_mode != Game_Mode::Survival || !m_player_ptr->is_alive() || m_player_ptr->is_riding()) return;
    if (m_tool_impulse_cooldown > 0.0f) return;

    const Item_Stack held = m_inventory_ptr->get_selected_stack();
    if (held.is_empty()) return;
    const Block_Properties& props = get_block_props(held.type);
    // В жидкости берём impulse_speed_water, если он задан (копьё слабо тянет в воде, трезубец сильно).
    const float speed = (m_player_ptr->is_in_liquid() && props.impulse_speed_water >= 0.0f)
        ? props.impulse_speed_water : props.impulse_speed;
    if (speed <= 0.0f) return;

    m_tool_impulse_cooldown = props.impulse_cooldown >= 0.0f ? props.impulse_cooldown : Config::tool_impulse_cooldown;
    m_player_ptr->apply_impulse(m_camera_ptr->get_front(), speed);
    m_audio.play(m_player_ptr->is_in_liquid()?Audio::Sound::Splash:Audio::Sound::Throw,glm::vec3(0),.8f,2,true);
    m_player_ptr->add_exhaustion(Config::exhaustion_attack);
    m_inventory_ptr->damage_selected_tool(1);
}

void Game::render_gameplay(bool show_gameplay_hud) {
    OC_ZONE("Game::render_gameplay");
    if (m_window_ptr->get_width() <= 0 || m_window_ptr->get_height() <= 0) {
        return;
    }
    // Если включено сглаживание или зерно, мир рисуется в промежуточный буфер; до хотбара (он — поверх
    // постобработки) буфер сворачивается в кадр.
    const bool vulkan = m_window_ptr->is_vulkan();
    const bool scene_is_post_processed = !vulkan && m_renderer_ptr->begin_scene(m_window_ptr->get_width(),
                                                                     m_window_ptr->get_height());

    glm::vec3 sky_color = m_weather.apply_to_sky(m_day_night_cycle.get_sky_color());
    const std::string& active_dimension = m_world_settings.dimension;
    if (active_dimension == "nether") {
        constexpr std::array<glm::vec3,5> fog={
            glm::vec3(0.115f,0.033f,0.034f), // Ember Barrens
            glm::vec3(0.135f,0.025f,0.050f), // Bloodroot Groves
            glm::vec3(0.027f,0.102f,0.122f), // Azure Sporewoods
            glm::vec3(0.060f,0.068f,0.091f), // Echo Valleys
            glm::vec3(0.072f,0.068f,0.080f)  // Obsidian Deltas
        };
        const int biome=m_world_generator ? m_world_generator->get_nether_biome(
            int(m_camera_ptr->get_position().x),int(m_camera_ptr->get_position().z)) : 0;
        sky_color=fog[size_t(std::clamp(biome,0,4))];
    }
    else if (active_dimension == "end") sky_color = glm::vec3(0.044f, 0.033f, 0.082f);
    // Vulkan's moonless sky must not glow like daytime. Keep GL tuning intact.
    const float vkDaylight=m_day_night_cycle.get_sky_brightness();
    if(vulkan && active_dimension=="overworld")sky_color*=glm::mix(0.37f,1.0f,vkDaylight);
    if (!vulkan) m_renderer_ptr->clear_screen(sky_color.r, sky_color.g, sky_color.b);

    const float aspect_ratio = static_cast<float>(m_window_ptr->get_width()) /
                               static_cast<float>(m_window_ptr->get_height());

    // Only rendering uses the interpolated pose. Input rays, physics and streaming
    // continue to use the real tick state. Mouse orientation remains per-frame.
    const auto render_pose = visual_player_pose();
    Camera render_camera = *m_camera_ptr;
    render_camera.set_position(render_pose.eye());
    const auto view = render_camera.get_view_matrix();
    const auto projection = render_camera.get_projection_matrix(aspect_ratio);
    const glm::vec3 camera_position = render_camera.get_position();
    std::vector<Renderable_Chunk> gl_renderable;
    if (!vulkan) {
        const Frustum frustum(projection * view);
        gl_renderable = m_chunk_manager_ptr->get_renderable_chunks(
            &frustum, &camera_position, m_renderer_ptr->get_flora_render_distance(), m_spectator);
    }
    const auto& renderable = vulkan ? m_chunk_manager_ptr->get_vulkan_resident_chunks() : gl_renderable;
    // Real Game -> Vulkan chunk stream. No duplicate frustum query or CPU meshing.
    if (m_vulkan_chunk_feed.active()) {
        const glm::vec3 stream_eye = current_player_pose().eye();
        m_vulkan_chunk_feed.setPriorityCenter({
            static_cast<int32_t>(std::floor(double(stream_eye.x) / Config::chunk_size)),
            static_cast<int32_t>(std::floor(double(stream_eye.y) / Config::chunk_height)),
            static_cast<int32_t>(std::floor(double(stream_eye.z) / Config::chunk_size))});
        size_t packets=4;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        static const bool lightPilot=[](){const char* s=std::getenv("OPTICRAFT_VULKAN_RESIDENT_LIGHT_PILOT");
            return !s || std::string_view(s)!="0";}();
        m_vulkan_chunk_feed.setResidentLightPilot(lightPilot && m_vulkan_game_mirror &&
            m_vulkan_game_mirror->residentLightPilotAvailable());
        if(m_vulkan_game_mirror){
            m_vulkan_chunk_feed.setTrackedBudget(m_vulkan_game_mirror->cpuMirrorCapacity());
            if(m_vulkan_game_mirror->pendingUploads()>=32)packets=0;
        }
#endif
        m_vulkan_chunk_feed.acceptFrame(renderable, *m_chunk_manager_ptr,static_cast<int32_t>(m_world_generator->get_dimension_id()),packets);
    }
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (m_vulkan_game_mirror) {
        const auto heldBlock=m_inventory_ptr->get_selected_block();
        const auto emission=Block_Registry::get_instance().get_properties(heldBlock).light_emission;
        std::array<float,4> heldLight{1.f,0.74f,0.43f,float(std::clamp(emission,0,15))};
        if(heldBlock==Block_Types::Sun_Stone)heldLight={1.f,0.91f,0.70f,heldLight[3]};
        m_vulkan_game_mirror->setWorld(projection * view,sky_color,camera_position,
            terrain_ambient(scene_ambient()*(active_dimension=="overworld"?glm::mix(0.32f,1.0f,vkDaylight):1.0f)),
            Visual_Render_Distance::fog_end(get_effective_visual_distance(),m_camera_ptr->get_far_clip()),
            active_dimension=="overworld"?m_day_night_cycle.get_sun_direction():glm::vec3(0.0f),heldLight);
        const auto nearby=m_chunk_manager_ptr->collect_visual_block_lights(camera_position,16);
        std::array<OptiCraft::Vulkan::ScenePointLight,16> localLights{};
        for(size_t i=0;i<nearby.size();++i){
            localLights[i].centerRadius=nearby[i].center_radius;
            localLights[i].colorIntensity=nearby[i].color_intensity;
        }
        m_vulkan_game_mirror->setSceneLights({localLights.data(),nearby.size()});
        constexpr float strengths[Config::vignette_level_count]={0.0f,0.17f,0.34f,0.55f};
        m_vulkan_game_mirror->setVignetteStrength(strengths[std::clamp(m_vignette_level,0,Config::vignette_level_count-1)]);
        if(active_dimension=="overworld"){
            float cloudiness=0.18f;
            switch(m_weather.get_weather()){
                case Weather::Clear: cloudiness=0.18f; break;
                case Weather::Cloudy: cloudiness=0.62f; break;
                case Weather::Rain: cloudiness=0.85f; break;
            }
            m_vulkan_game_mirror->setSkyBodies(projection*view,camera_position,
                m_camera_ptr->get_right(),m_camera_ptr->get_up(),
                m_day_night_cycle.get_sun_direction(),m_day_night_cycle.get_moon_direction(),
                m_day_night_cycle.get_sun_darkness(),m_day_night_cycle.get_moon_darkness(),
                m_day_night_cycle.get_moon_illumination(),
                float(m_tick.current_tick())*0.05f,
                m_day_night_cycle.get_sky_brightness(),
                cloudiness);
        }
    }
#endif
    m_dropped_items_mesh.clear();
    // Rebuild only this small overlay at tick or camera-cell changes.
    // No writes to voxels, generation requests or chunk remeshes.
    const glm::ivec3 copper_center(glm::floor(camera_position));
    const uint64_t copper_tick=m_tick.current_tick();
    if(!m_copper_visual_tick||*m_copper_visual_tick!=copper_tick||m_copper_visual_center!=copper_center){
        m_copper_visual_tick=copper_tick;m_copper_visual_center=copper_center;
        m_copper_wire_visual.clear();
        const auto candidates=m_logic.nearby_powered_wires(copper_center,Copper_Wire_Visual::radius,Copper_Wire_Visual::budget);
        if(!candidates.empty()){
            const auto world=make_chunk_world(*m_chunk_manager_ptr);
            const auto read=[&](glm::ivec3 p){return world.loaded(p.x,p.y,p.z)?world.type(p.x,p.y,p.z):Block_Types::Air;};
            const auto meta=[&](glm::ivec3 p)->uint8_t{return world.loaded(p.x,p.y,p.z)?world.meta(p.x,p.y,p.z):0;};
            for(const auto& wire:candidates){
                if(!Logic_Manager::is_wire(read(wire.pos)))continue;
                const auto shape=wire_shape_meta(meta(wire.pos),wire.pos,read,meta);
                Copper_Wire_Visual::append(m_copper_wire_visual,wire.pos,shape,wire.level);
            }
        }
    }
    m_dropped_items_mesh.insert(m_dropped_items_mesh.end(),m_copper_wire_visual.begin(),m_copper_wire_visual.end());
    Effect_Particles effect_particles(m_dropped_items_mesh,view,float(m_tick.current_tick()%120000u)*.05f);
    if (!vulkan) {

    if (active_dimension != "nether" && active_dimension != "end") {
        float cloudiness=0.18f;
        switch(m_weather.get_weather()){
            case Weather::Clear: cloudiness=0.18f; break;
            case Weather::Cloudy: cloudiness=0.62f; break;
            case Weather::Rain: cloudiness=0.85f; break;
        }
        m_renderer_ptr->draw_sky(
            camera_position,
            m_camera_ptr->get_right(),
            m_camera_ptr->get_up(),
            view,
            projection,
            m_day_night_cycle.get_sun_direction(),
            m_day_night_cycle.get_moon_direction(),
            m_day_night_cycle.get_moon_illumination(),
            m_day_night_cycle.get_sun_darkness(),
            m_day_night_cycle.get_moon_darkness(),
            float(m_tick.current_tick()) * 0.05f,
            m_day_night_cycle.get_sky_brightness(),
            cloudiness
        );
    }

    // Мобы рисуются между непрозрачным миром и водой (см. before_liquid в Renderer::render_chunks),
    // чтобы вода закрывала их, когда они под поверхностью.
    const auto draw_mobs = [this, &view, &projection,&effect_particles]() {
        if (Shader* mob_shader = m_renderer_ptr->get_mob_shader()) {
            m_mobs.render(*mob_shader, view, projection, scene_ambient(),&effect_particles);
            if(m_world_settings.dimension=="overworld")
                m_villages.render(*mob_shader,view,projection,scene_ambient(),&effect_particles);
            // Тело игрока: видно при взгляде вниз (голова скрыта, см. Player_Model).
            if (m_player_ptr->is_alive()&&!m_player_ptr->effects().has(Status_Effect::Invisibility)) {
                m_player_model.render_world(*mob_shader, view, projection, scene_ambient());
            }
        }
    };
    m_renderer_ptr->render_chunks(renderable, view, projection,
                                  terrain_ambient(scene_ambient()), m_spectator, draw_mobs,
                                  camera_position, sky_color,
                                  active_dimension=="overworld"?m_day_night_cycle.get_sun_direction():glm::vec3(0), true);

    // Выпавшие предметы: одна динамическая геометрия на все, тем же атласом, что и блоки.
    m_dropped_items_ptr->build_mesh(m_dropped_items_mesh, *m_chunk_manager_ptr);
    m_renderer_ptr->render_dropped_items(m_dropped_items_mesh, view, projection,
                                         terrain_ambient(scene_ambient()));

    } // legacy GL world, entities and dropped-item passes
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (vulkan&&m_vulkan_game_mirror) {
        if (Shader* mob_shader = m_renderer_ptr->get_mob_shader()) {
            const Mob::EntitySink sink=[this](OptiCraft::Vulkan::EntityDraw&& draw){m_vulkan_game_mirror->submitEntity(std::move(draw));};
            const Mob::ScopedEntitySink capture(sink);
            m_mobs.render(*mob_shader,view,projection,scene_ambient(),&effect_particles);
            if(active_dimension=="overworld")m_villages.render(*mob_shader,view,projection,scene_ambient(),&effect_particles);
            if(m_player_ptr->is_alive()&&!m_player_ptr->effects().has(Status_Effect::Invisibility))m_player_model.render_world(*mob_shader,view,projection,scene_ambient());
        }
        m_dropped_items_ptr->build_mesh(m_dropped_items_mesh,*m_chunk_manager_ptr);
        m_vulkan_game_mirror->submitItems(m_dropped_items_mesh);
    }
#endif

    // Подводный фильтр рисуется ДО виньетки, чтобы затемнение краёв ложилось
    // поверх синевы, а не наоборот.
    if (is_camera_underwater(camera_position)) {
        m_hud_ptr->draw_underwater_overlay(m_window_ptr->get_width(), m_window_ptr->get_height());
    }

    m_hud_ptr->draw_vignette(m_window_ptr->get_width(), m_window_ptr->get_height());

    if (show_gameplay_hud && m_block_interaction_ptr->has_target()) {
        const auto& hit = m_block_interaction_ptr->get_current_hit();
        if (hit.has_box) {
            m_hud_ptr->draw_box_highlight(hit.box_lo, hit.box_hi, view, projection);
        } else {
            m_hud_ptr->draw_block_highlight(
                glm::ivec3(hit.block_x, hit.block_y, hit.block_z),
                view,
                projection
            );
        }
    }

    if (scene_is_post_processed) m_renderer_ptr->end_scene_and_post();

    if(Player_Model::enabled&&show_gameplay_hud&&m_player_ptr->is_alive()&&!m_spectator&&(m_bow_charge>0.f||m_drink_progress>0.f)){
        const auto item=m_inventory_ptr->get_selected_block();
        if(item==m_use_item&&m_inventory_ptr->get_selected_index()==m_use_slot)
            m_hud_ptr->draw_item_use(m_window_ptr->get_width(),m_window_ptr->get_height(),m_renderer_ptr->get_texture_atlas(),get_block_props(item).uv_icon,m_bow_charge>0.f,m_bow_charge>0.f?m_bow_charge:m_drink_progress/.8f);
    }
    // Хотбар всегда на экране во время игры (как в Minecraft — виден и на паузе/инвентаре),
    // а не только когда show_gameplay_hud (это относится к прицелу/подсветке блока).
    {
        std::vector<Hud_Inventory_Slot> hotbar;
        for (size_t i = 0; i < m_inventory_ptr->get_hotbar_slot_count(); ++i) {
            hotbar.push_back(make_hud_slot(m_inventory_ptr->get_hotbar_slot(i)));
        }
        m_hud_ptr->draw_hotbar(
            m_window_ptr->get_width(),
            m_window_ptr->get_height(),
            m_renderer_ptr->get_texture_atlas(),
            hotbar,
            m_inventory_ptr->get_selected_index(),
            m_game_mode == Game_Mode::Survival
        );
    }

    if(minimap_panel_open())m_hud_ptr->draw_minimap_panel(m_window_ptr->get_width(),m_window_ptr->get_height(),m_minimap,render_pose.feet);
    if (show_gameplay_hud) {
        if(m_minimap.enabled&&minimap_item_allowed()&&m_minimap.world_labels) m_hud_ptr->draw_waypoint_labels(m_window_ptr->get_width(),m_window_ptr->get_height(),projection*view,render_pose.feet,m_minimap.visible_waypoints(render_pose.feet));
        if(m_minimap.enabled&&minimap_item_allowed()) m_hud_ptr->draw_minimap(m_window_ptr->get_width(),m_window_ptr->get_height(),
            m_minimap.view(render_pose.feet,m_camera_ptr->get_front(),m_minimap_entities));
        const auto boss_bars = m_mobs.boss_bars(m_player_ptr->get_position());
        for (size_t i=0; i<boss_bars.size(); ++i) {
            const auto& bar=boss_bars[i];
            m_hud_ptr->draw_boss_bar(m_window_ptr->get_width(),m_window_ptr->get_height(),
                                     bar.name,bar.health,bar.max_health,bar.state,static_cast<int>(i));
        }
        m_hud_ptr->draw_crosshair(m_window_ptr->get_width(), m_window_ptr->get_height(),
                                  m_block_interaction_ptr->has_target());
        m_hud_ptr->draw_effect_status(m_window_ptr->get_width(),m_window_ptr->get_height(),m_player_ptr->effects());
        // Inspect the real target, not the held item or a hypothetical generator block.
        const auto& hit=m_block_interaction_ptr->get_current_hit();
        if(hit.hit&&Logic_Manager::is_wire(hit.block_type)){
            const glm::ivec3 p{hit.block_x,hit.block_y,hit.block_z};
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(p.x,p.y,p.z);
            if(m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z)&&
               Logic_Manager::is_wire(m_chunk_manager_ptr->get_block_world(p.x,p.y,p.z)))
                m_hud_ptr->draw_copper_signal(m_window_ptr->get_width(),m_window_ptr->get_height(),m_logic.wire_signal(p));
        }
        if(m_bow_charge>0.f||m_drink_progress>0.f)m_hud_ptr->draw_action_progress(m_window_ptr->get_width(),m_window_ptr->get_height(),m_bow_charge>0.f?m_bow_charge:m_drink_progress/.8f,glm::vec4(.35f,.75f,.95f,1.f));
        // Сердца и ножки — только в Survival (в Creative игрок неуязвим и не голодает).
        if (m_game_mode == Game_Mode::Survival) {
            m_hud_ptr->draw_experience(m_window_ptr->get_width(),m_window_ptr->get_height(),
                m_inventory_ptr->xp_level(),m_inventory_ptr->xp_progress());
            m_hud_ptr->draw_player_status(
                m_window_ptr->get_width(),
                m_window_ptr->get_height(),
                m_player_ptr->get_health(),
                m_player_ptr->get_max_health(),
                m_player_ptr->get_food_level(),
                m_player_ptr->get_max_food(),
                m_player_ptr->get_air(),
                m_player_ptr->get_max_air()
            );
            // Полоска под прицелом: прогресс ломания блока (жёлтая) или поедания (зелёная).
            const float eat_progress = m_block_interaction_ptr->get_eat_progress();
            const float break_progress = m_block_interaction_ptr->get_break_progress();
            if (eat_progress > 0.0f) {
                m_hud_ptr->draw_action_progress(m_window_ptr->get_width(), m_window_ptr->get_height(),
                                                eat_progress, glm::vec4(0.45f, 0.85f, 0.3f, 0.95f));
            } else if (break_progress > 0.0f) {
                m_hud_ptr->draw_action_progress(m_window_ptr->get_width(), m_window_ptr->get_height(),
                                                break_progress, glm::vec4(1.0f, 0.85f, 0.2f, 0.95f));
            }
        }
    }

    // Чат рисуется поверх хотбара/полосок; лог виден и на паузе (сообщения не пропадают
    // молча), а строка ввода — только пока чат открыт.
    m_hud_ptr->draw_chat_overlay(
        m_window_ptr->get_width(),
        m_window_ptr->get_height(),
        m_chat_log,
        m_chat_input,
        m_chat_open,
        std::fmod(static_cast<float>(glfwGetTime()), 1.0f) < 0.5f
    );

    if (m_show_debug_hud) {
        Hud_Debug_Stats stats{};
        stats.fps = m_current_fps;
        stats.frame_time_ms = m_last_raw_frame_ms;
        stats.player_position = m_player_ptr->get_position();
        stats.seed = m_world_settings.seed;
        stats.generation_folder = m_generation_folder;
        stats.chunks_loaded = m_chunk_manager_ptr->get_loaded_count();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if(is_vulkan_renderer() && m_vulkan_game_mirror){
            stats.vulkan_gpu_world=true;
            stats.frame_time_ms=m_current_fps>0.0f?1000.0f/m_current_fps:0.0f;
            stats.gpu_owned_chunks=m_vulkan_game_mirror->ownedCount();
            stats.gpu_owned_capacity=m_vulkan_game_mirror->ownedCapacity();
            stats.gpu_owned_cpu_radius_at_attach=m_vulkan_game_mirror->ownedCpuRadiusAtAttach();
            stats.gpu_requested_window_slots=Gpu_World_Streaming::requestedGpuSlots(
                m_chunk_manager_ptr->gpu_world_window());
            stats.gpu_owned_pressure=m_vulkan_game_mirror->ownedPressure();
            stats.gpu_mesh_pending=m_vulkan_game_mirror->pendingMeshes();
            stats.gpu_generation_pending=m_vulkan_game_mirror->ownedGenerationPending();
            stats.gpu_visual_scan_position=m_chunk_manager_ptr->gpu_visual_scan_position();
            stats.gpu_visual_scan_total=m_chunk_manager_ptr->gpu_visual_scan_count();
            stats.cpu_render_radius=m_render_distance;
            stats.visual_render_radius=get_effective_visual_distance();
        }
#endif
        stats.process_rss_mib = process_rss_mib();
        stats.chunks_rendered = m_renderer_ptr->get_last_rendered_chunk_count();
        stats.triangles_rendered = m_renderer_ptr->get_last_rendered_triangle_count();
        stats.sections_rendered = m_renderer_ptr->get_last_rendered_section_count();
        stats.sections_culled = m_renderer_ptr->get_last_culled_section_count();
        stats.sections_occluded = m_renderer_ptr->get_last_occluded_section_count();
        stats.is_flying = m_player_ptr->is_flying();
        stats.day_night_normalized_time = m_day_night_cycle.get_normalized_time();
        stats.biome_name = m_world_generator->get_biome_name(
            static_cast<int>(std::floor(stats.player_position.x)),
            static_cast<int>(std::floor(stats.player_position.y)),
            static_cast<int>(std::floor(stats.player_position.z))
        );
        stats.effects_line = describe_effects(m_player_ptr->effects());

        if (m_show_debug_extended) {
            stats.extended = true;
            stats.frame_min_ms = m_last_frame_min_ms;
            stats.frame_avg_ms = m_last_frame_avg_ms;
            stats.frame_max_ms = m_last_frame_max_ms;
            stats.update_cpu_ms = m_last_update_cpu_ms;
            stats.render_cpu_ms = m_last_render_cpu_ms;
            stats.render_gpu_ms = m_renderer_ptr->get_last_gpu_frame_ms();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
            if(stats.vulkan_gpu_world && m_vulkan_game_mirror)
                stats.render_gpu_ms=static_cast<float>(m_vulkan_game_mirror->gpuTimes()[0]);
#endif
            stats.tps = m_current_tps;
            stats.tps_target = 20.f*m_tick.speed();
            stats.tick_backlog = m_tick.backlog_ticks();
            stats.tick_dropped = m_tick.dropped_ticks();
            const Mobs_Update::Mob_Debug_Counts counts = m_mobs.debug_counts();
            stats.hostile_count = counts.hostile;
            stats.passive_count = counts.passive;
            const Chunk_Manager::Chunk_Work_Stats work = m_chunk_manager_ptr->get_work_stats();
            stats.chunk_mesh_pending = work.mesh_pending;
            stats.chunk_mesh_requeued = work.mesh_requeued;
            stats.chunk_loads_requested = work.loads_requested;
            stats.chunk_generation_jobs_queued = work.generation_jobs_queued;
            stats.chunk_mesh_jobs_queued = work.mesh_jobs_queued;
            stats.chunk_columns_backlogged = work.columns_backlogged;
            stats.target_lines = m_mobs.debug_target_lines();
        }

        m_hud_ptr->draw_debug_overlay(m_window_ptr->get_width(), m_window_ptr->get_height(), stats);
    }

    static int frame_counter = 0;
    if (++frame_counter % 60 == 0) {
        log_stats();
    }
}

// ============================================================================
//  Изометрический снимок мира (F7)
// ============================================================================
bool Game::start_iso_capture() {
    if (m_window_ptr && m_window_ptr->is_vulkan()) return false; // capture pipeline is GL-only
    if (!m_chunk_manager_ptr || !m_player_ptr || !m_renderer_ptr) return false;
    if (m_iso_capture_ptr) {
        // Предыдущий PNG ещё пишется в фоне — второй снимок параллельно не начинаем.
        if (!m_iso_capture_ptr->is_finished()) {
            push_chat_message(tr("iso.busy"), true);
            return false;
        }
        poll_iso_capture_result();
    }

    int radius = Config::iso_capture_radius_chunks;
    // Отладочный хук: OPTICRAFT_ISO_RADIUS=N — меньший радиус для быстрых проверок.
    if (const char* override_radius = std::getenv("OPTICRAFT_ISO_RADIUS")) {
        const int value = std::atoi(override_radius);
        if (value > 0) radius = value;
    }

    m_iso_capture_ptr = std::make_unique<Isometric_Capture>(*m_chunk_manager_ptr, *m_renderer_ptr);
    if (!m_iso_capture_ptr->start(m_player_ptr->get_position(), radius,
                                  m_day_night_cycle.get_sky_color(),
                                  m_day_night_cycle.get_ambient_intensity())) {
        m_iso_capture_ptr.reset();
        return false;
    }
    return true;
}

void Game::update_iso_capture() {
    if (m_iso_capture_ptr) m_iso_capture_ptr->update();
}

void Game::cancel_iso_capture() {
    if (m_iso_capture_ptr) m_iso_capture_ptr->cancel();
}

void Game::render_iso_capture_overlay() {
    if (!m_iso_capture_ptr) {
        clear_menu_frame();
        return;
    }
    const Isometric_Capture& capture = *m_iso_capture_ptr;
    std::string status;
    switch (capture.get_stage()) {
        case Isometric_Capture::Stage::Planning:   status = tr("iso.stage.planning"); break;
        case Isometric_Capture::Stage::Generating:
            status = tr("iso.stage.generating",
                        {std::to_string(capture.get_chunks_loaded()), std::to_string(capture.get_chunks_total())});
            break;
        case Isometric_Capture::Stage::Lighting:   status = tr("iso.stage.lighting"); break;
        case Isometric_Capture::Stage::Meshing:    status = tr("iso.stage.meshing"); break;
        case Isometric_Capture::Stage::Rendering:
            status = tr("iso.stage.rendering",
                        {std::to_string(capture.get_tiles_done()), std::to_string(capture.get_tiles_total())});
            break;
        case Isometric_Capture::Stage::Saving:
        case Isometric_Capture::Stage::Finished:   status = tr("iso.stage.saving"); break;
    }
    render_loading_screen(tr("iso.title"), status, capture.get_progress());
}

void Game::poll_iso_capture_result() {
    if (!m_iso_capture_ptr || !m_iso_capture_ptr->is_finished()) return;
    if (m_iso_capture_ptr->has_succeeded()) {
        push_chat_message(tr("iso.saved", {m_iso_capture_ptr->get_output_path()}));
    } else if (!m_iso_capture_ptr->was_cancelled()) {
        const std::string& error = m_iso_capture_ptr->get_error();
        push_chat_message(tr("iso.failed", {error.empty() ? m_iso_capture_ptr->get_output_path() : error}), true);
    }
    m_iso_capture_ptr.reset();
    // Отладочный хук (см. State_Playing::update): после автотеста снимка выходим из игры.
    if (std::getenv("OPTICRAFT_ISO_AUTOTEST")) request_exit();
}

void Game::log_stats() {
    std::cout << "\n=== Stats ===\n";
    std::cout << "Chunks loaded: " << m_chunk_manager_ptr->get_loaded_count() << "\n";
    std::cout << "Chunks rendered: " << m_renderer_ptr->get_last_rendered_chunk_count() << "\n";
    std::cout << "Player pos: "
              << static_cast<int>(m_player_ptr->get_position().x) << ", "
              << static_cast<int>(m_player_ptr->get_position().y) << ", "
              << static_cast<int>(m_player_ptr->get_position().z) << "\n";
    std::cout << "=============\n\n";
}

void Game::switch_to_opengl() {
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (!m_vulkan_game_mirror) return;
    if(m_hud_ptr)m_hud_ptr->set_ui_sink({});
    set_vulkan_chunk_sink({},{});
    if(m_vulkan_game_mirror)m_vulkan_game_mirror->detachWorld();
    if(m_chunk_manager_ptr)m_chunk_manager_ptr->set_vulkan_worldgen(nullptr);
    m_vulkan_game_mirror.reset();
    m_window_ptr->select_vulkan(false);
    if (m_chunk_manager_ptr) m_chunk_manager_ptr->set_vulkan_primary(false);
    m_input_ptr->rebind_window(m_window_ptr->get_glfw_ptr());
#endif
}

void Game::shutdown() {
    if (m_is_shutdown) {
        return;
    }
    m_is_shutdown = true;

    LOG_INFO("Shutting down...");
    m_audio.shutdown();
    m_is_running = false;
    save_world();
    m_minimap.flush_tiles(true);
    if (m_input_ptr) save_options();

#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    // Detach callbacks BEFORE releasing GPU buffers or the window.
    if (m_hud_ptr) m_hud_ptr->set_ui_sink({});
    set_vulkan_chunk_sink({}, {});
    if(m_vulkan_game_mirror)m_vulkan_game_mirror->detachWorld();
    if(m_chunk_manager_ptr)m_chunk_manager_ptr->set_vulkan_worldgen(nullptr);
    m_vulkan_game_mirror.reset();
#endif
    m_application_ptr.reset();
        m_villages.clear();
        m_mobs.shutdown();  // мобы держат GL-ресурсы: очищаются до GL-контекста (см. Mobs_Update.h)
    m_hud_ptr.reset();
    m_block_interaction_ptr.reset();
    m_chunk_manager_ptr.reset();
    m_renderer_ptr.reset();
    m_world_generator.reset();
    Atlas_Registry::get_instance().clear();
    m_player_ptr.reset();
    m_camera_ptr.reset();
    m_input_ptr.reset();
    m_window_ptr.reset();
    glfwTerminate();

    LOG_INFO("OptiCraft exited");
}

bool Game::is_key_pressed(int key) const {
    return m_input_ptr->is_key_pressed(key);
}

bool Game::is_mouse_button_pressed(int button) const {
    return m_input_ptr->is_mouse_button_pressed(button);
}

bool Game::is_mouse_button_held(int button) const {
    return m_input_ptr->is_mouse_button_held(button);
}

void Game::request_exit() {
    m_is_running = false;
}

std::string Game::get_game_mode_name() const {
    if (m_spectator) return "SPECTATOR";
    return m_game_mode == Game_Mode::Survival ? "SURVIVAL" : "CREATIVE";
}

void Game::apply_game_mode(Game_Mode mode, bool spectator) {
    const bool survival = mode == Game_Mode::Survival;
    m_game_mode = mode;
    m_spectator = !survival && spectator;   // наблюдатель — это Creative с полётом сквозь блоки
    m_inventory_ptr->set_mode(m_game_mode);
    m_mobs.set_hostiles_enabled(true);
    m_player_ptr->set_fall_damage_enabled(survival);
    m_player_ptr->set_hunger_enabled(survival);
    // Творческий режим: ходим по земле, полёт — двойным прыжком (или /fly). Наблюдатель летает всегда, сквозь блоки.
    m_player_ptr->set_flying(m_spectator);
    m_player_ptr->set_double_jump_flight(!survival && !m_spectator);
    m_player_ptr->set_noclip(m_spectator);
    m_block_interaction_ptr->cancel_actions();
    if (survival) {
        // Чтобы не словить "долг" урона за падение, случившееся ещё в Creative/полёте.
        m_player_ptr->reset_fall_tracking();
    }
}

void Game::toggle_game_mode() {
    apply_game_mode(m_game_mode == Game_Mode::Creative ? Game_Mode::Survival : Game_Mode::Creative, false);
}

void Game::cycle_game_mode() {
    // F1: Survival → Creative (полёт с коллизиями) → наблюдатель (полёт без коллизий) → Survival.
    if (m_game_mode == Game_Mode::Survival) {
        apply_game_mode(Game_Mode::Creative, false);
    } else if (!m_spectator) {
        apply_game_mode(Game_Mode::Creative, true);
    } else {
        apply_game_mode(Game_Mode::Survival, false);
    }
}

// ============================================================================
//  Чат
// ============================================================================

void Game::open_chat(bool with_slash) {
    m_chat_open = true;
    m_chat_input = with_slash ? "/" : "";
    m_chat_history_index = -1;
    m_chat_history_draft.clear();
    m_backspace_timer = 0.0f;
    // Игрок стоит на паузе вместе со всем миром (см. State_Playing::update), но последний
    // ввод движения мог остаться "зажатым" — гасим, чтобы после закрытия чата он не побежал.
    m_player_ptr->set_movement_input({0.0f, 0.0f, false, false},
                                     m_camera_ptr->get_front(), m_camera_ptr->get_right());
    set_gameplay_input_active(false);
}

void Game::close_chat() {
    if (!m_chat_open) return;
    m_chat_open = false;
    m_chat_input.clear();
    m_chat_history_index = -1;
    set_gameplay_input_active(true);
}

void Game::push_chat_message(const std::string& text, bool is_error) {
    // Многострочные ответы (например /help) режем на отдельные строки лога.
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        if (end > start) {
            m_chat_log.push_back({text.substr(start, end - start), is_error, k_chat_line_seconds});
        }
        if (end == text.size()) break;
        start = end + 1;
    }
    if (m_chat_log.size() > k_chat_log_capacity) {
        m_chat_log.erase(m_chat_log.begin(),
                         m_chat_log.begin() + static_cast<std::ptrdiff_t>(m_chat_log.size() - k_chat_log_capacity));
    }
}

void Game::update_chat(float delta_time) {
    for (Hud_Chat_Line& line : m_chat_log) {
        line.time_left = std::max(0.0f, line.time_left - delta_time);
    }
    if (!m_chat_open) return;

    // Backspace: сразу по нажатию, потом автоповтор при удержании.
    if (m_input_ptr->is_key_pressed(GLFW_KEY_BACKSPACE)) {
        Utf8::pop_back(m_chat_input);
        m_backspace_timer = 0.4f;
    } else if (m_input_ptr->is_key_held(GLFW_KEY_BACKSPACE)) {
        m_backspace_timer -= delta_time;
        if (m_backspace_timer <= 0.0f) {
            Utf8::pop_back(m_chat_input);
            m_backspace_timer = 0.04f;
        }
    }
}

void Game::submit_chat_line() {
    const std::string line = m_chat_input;
    close_chat();
    if (line.empty()) return;

    if (m_chat_history.empty() || m_chat_history.back() != line) {
        m_chat_history.push_back(line);
        if (m_chat_history.size() > 50) m_chat_history.erase(m_chat_history.begin());
    }

    if (line[0] == '/') {
        run_command(line.substr(1));
    } else {
        push_chat_message("<You> " + line);
    }
}

void Game::chat_history_prev() {
    if (m_chat_history.empty()) return;
    if (m_chat_history_index < 0) {
        m_chat_history_draft = m_chat_input;
        m_chat_history_index = static_cast<int>(m_chat_history.size()) - 1;
    } else if (m_chat_history_index > 0) {
        --m_chat_history_index;
    }
    m_chat_input = m_chat_history[static_cast<size_t>(m_chat_history_index)];
}

void Game::chat_history_next() {
    if (m_chat_history_index < 0) return;
    if (++m_chat_history_index >= static_cast<int>(m_chat_history.size())) {
        m_chat_history_index = -1;
        m_chat_input = m_chat_history_draft;
    } else {
        m_chat_input = m_chat_history[static_cast<size_t>(m_chat_history_index)];
    }
}

void Game::chat_autocomplete() {
    const std::vector<std::string> options = get_command_completions(m_chat_input);
    if (options.empty()) return;

    if (options.size() == 1) {
        m_chat_input = options[0] + " ";
        return;
    }

    // Несколько вариантов: дописываем общий префикс, а сами варианты показываем в чате.
    std::string common = options[0];
    for (const std::string& option : options) {
        size_t n = 0;
        while (n < common.size() && n < option.size() && common[n] == option[n]) ++n;
        common.resize(n);
    }
    if (common.size() > m_chat_input.size()) m_chat_input = common;

    const size_t last_space = options[0].find_last_of(' ');
    std::string list;
    for (const std::string& option : options) {
        if (!list.empty()) list += "  ";
        list += option.substr(last_space == std::string::npos ? 0 : last_space + 1);
    }
    push_chat_message(list);
}

void Game::run_command(const std::string& line) {
    std::istringstream words(line);
    std::string command; words >> command;
    std::transform(command.begin(),command.end(),command.begin(),[](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    if (m_chunk_manager_ptr && !m_tick.in_tick() && command != "tick") {
        m_tick.events().emit(World_Command{line});
        return;
    }
    std::string reply;
    const bool ok = execute_command(*this, line, reply);
    if (!reply.empty()) push_chat_message(reply, !ok);
    LOG_INFO("[command] /" + line + " -> " + (ok ? "ok: " : "FAILED: ") + reply);
}

// ============================================================================
//  API команд
// ============================================================================

void Game::teleport_player(const glm::vec3& pos) {
    if(m_mobs.is_riding())apply_mob_result(m_mobs.dismount(false,mob_view(),Mob_Blocked_Fn{}));
    reset_audio_world();
    m_player_ptr->set_position(pos);
    reset_player_interpolation();
    m_player_ptr->reset_velocity();
    m_player_ptr->reset_fall_tracking(); // иначе телепорт вниз засчитался бы как падение
    m_camera_ptr->set_position(pos + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f));
    // Сразу двигаем окно подгрузки чанков — иначе после дальнего телепорта мир пришлось бы ждать.
    m_chunk_manager_ptr->update_player_position(pos.x, pos.y, pos.z);
    m_block_interaction_ptr->cancel_actions();
}

bool Game::locate_biome(const std::string& name, glm::vec3& out_pos, std::string& out_biome_name) {
    std::string target = name;
    std::transform(target.begin(), target.end(), target.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::replace(target.begin(), target.end(), '_', ' ');
    if (target.empty()) return false;

    const glm::vec3 from = m_player_ptr->get_position();
    const bool underground = target.find("underground") != std::string::npos;

    auto lowered = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };

    // Проверка одной точки. Для подземных биомов ищем пещеру по глубине, для остальных —
    // берём поверхность (над морем — уровень воды, чтобы не телепортироваться на дно).
    auto probe = [&](int x, int z, bool exact, glm::vec3& pos, std::string& biome_out) -> bool {
        const int surface = m_world_generator->get_height(x, z);
        auto matches = [&](const std::string& biome) {
            const std::string l = lowered(biome);
            return exact ? (l == target) : (l.find(target) != std::string::npos);
        };
        if (!underground) {
            const int y = std::max(surface, World_Generator::sea_level());
            std::string biome = m_world_generator->get_biome_name(x, surface, z);
            if (!matches(biome)) return false;
            pos = glm::vec3(static_cast<float>(x) + 0.5f, static_cast<float>(y + 2), static_cast<float>(z) + 0.5f);
            biome_out = biome;
            return true;
        }
        for (int y = surface - 8; y > -120; y -= 6) {
            if (!m_world_generator->cave_at(x, y, z)) continue;
            std::string biome = m_world_generator->get_biome_name(x, y, z);
            if (!matches(biome)) continue;
            pos = glm::vec3(static_cast<float>(x) + 0.5f, static_cast<float>(y), static_cast<float>(z) + 0.5f);
            biome_out = biome;
            return true;
        }
        return false;
    };

    const float step = underground ? 64.0f : 48.0f;
    const int max_radius = underground ? 1200 : k_biome_search_radius;

    // Сначала точное совпадение ("mountains" не должно находить "High Mountains", если
    // обычные горы где-то есть), потом — частичное.
    for (int pass = 0; pass < 2; ++pass) {
        const bool exact = (pass == 0);

        // Свой чанк-центр тоже проверяем: игрок уже может стоять в нужном биоме.
        if (probe(static_cast<int>(std::floor(from.x)), static_cast<int>(std::floor(from.z)),
                  exact, out_pos, out_biome_name)) {
            return true;
        }
        for (float radius = step; radius <= static_cast<float>(max_radius); radius += step) {
            // Число точек на кольце пропорционально длине окружности — иначе на больших
            // радиусах между точками появлялись бы дыры шире самих биомов.
            const int points = std::max(8, static_cast<int>(6.2831853f * radius / step));
            for (int i = 0; i < points; ++i) {
                const float angle = static_cast<float>(i) / static_cast<float>(points) * 6.2831853f;
                const int x = static_cast<int>(std::floor(from.x + std::cos(angle) * radius));
                const int z = static_cast<int>(std::floor(from.z + std::sin(angle) * radius));
                if (probe(x, z, exact, out_pos, out_biome_name)) return true;
            }
        }
    }
    return false;
}

int Game::get_day_time_ticks() const {
    return static_cast<int>(std::floor(m_day_night_cycle.get_normalized_time() * 24000.0f)) % 24000;
}

void Game::set_day_time_ticks(int ticks) {
    const int wrapped = ((ticks % 24000) + 24000) % 24000;
    m_day_night_cycle.set_normalized_time(static_cast<float>(wrapped) / 24000.0f);
}

void Game::add_day_time_ticks(int ticks) {
    set_day_time_ticks(get_day_time_ticks() + ticks);
}


bool Game::minimap_item_allowed() const {
    if(m_minimap.required_item<0)return true;if(!m_inventory_ptr)return false;
    for(size_t i=0;i<m_inventory_ptr->get_hotbar_slot_count();++i){const auto slot=m_inventory_ptr->get_hotbar_slot(i);if(slot.type!=Block_Types::Air&&int(slot.type)==m_minimap.required_item&&(m_game_mode==Game_Mode::Creative||!slot.is_empty()))return true;}return false;
}
bool Game::minimap_dimension_waypoints(const std::string& dim,std::vector<Minimap::Marker>& out) const {
    if(!find_dimension_info(dim))return false;if(dim==m_world_settings.dimension){out=m_minimap.waypoints();return true;}
    Minimap other;const std::string suffix=dim=="overworld"?"":"_"+dim;
    other.bind(m_world_file.get_path().parent_path()/("waypoints"+suffix+".txt"),m_world_settings.seed);out=other.waypoints();return true;
}
Minimap& Game::minimap_for_commands(){m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);return m_minimap;}

void Game::kill_player() {
    reset_audio_world();
    m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);
    m_minimap.add_waypoint(m_player_ptr->get_position(),true);
    // Респавн в обоих режимах: в Survival так же случилось бы само после смерти, в Creative
    // игрок неуязвим и иначе команда ничего бы не делала.
    m_player_ptr->respawn(m_spawn_position);
    reset_player_interpolation();
    m_camera_ptr->set_position(m_spawn_position + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f));
    m_chunk_manager_ptr->update_player_position(m_spawn_position.x, m_spawn_position.y, m_spawn_position.z);
    m_block_interaction_ptr->cancel_actions();
}

void Game::set_game_mode(Game_Mode mode) {
    if (m_game_mode != mode || m_spectator) apply_game_mode(mode, false);
}

int Game::give_item(Block_Types type, int count) {
    return m_inventory_ptr->try_add(type, count);
}

bool Game::enchant_held_item(int level) {
    return m_inventory_ptr->enchant_selected_durability(level);
}

bool Game::build_dungeon(const glm::ivec3& origin, std::uint32_t seed) {
    if (!m_chunk_manager_ptr) return false;
    const Dungeon_Layout layout = make_dungeon_layout(seed);
    if(layout.rooms.empty())return false;
    // Отладочная команда ставит игрока в первую комнату, а не в её каменный пол.
    const auto& first=layout.rooms.front();
    const glm::ivec3 base{origin.x-first.x,origin.y-1,origin.z-first.z};
    // Пакетная запись пересчитывает свет и меши один раз, не на каждый блок.
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(layout.blocks.size());
    for(const Dungeon_Block& block:layout.blocks)
        writes.emplace_back(base+glm::ivec3{block.x,block.y,block.z},block.type);
    std::vector<glm::ivec3> changed;
    changed.reserve(writes.size());
    m_chunk_manager_ptr->set_blocks_world_batch(writes,changed);
    // Для команды /dungeon лут создаётся сразу. При природной генерации он
    // создаётся только при первом открытии сундука и затем сохраняется.
    for(const Dungeon_Block& chest:layout.chests){
        const auto cell=base+glm::ivec3{chest.x,chest.y,chest.z};
        if(m_chunk_manager_ptr->get_block_world(cell.x,cell.y,cell.z)!=Block_Types::Chest)continue;
        if(auto* entity=m_chunk_manager_ptr->get_block_entity(cell.x,cell.y,cell.z))
            Dungeon_Loot::fill(*entity,seed,cell.x,cell.y,cell.z);
    }
    return changed.size()==writes.size();
}

bool Game::build_mine(const glm::ivec3& origin, std::uint32_t seed) {
    if(!m_chunk_manager_ptr)return false;
    const Mine_Layout layout=make_mine_layout(seed);
    if(layout.blocks.empty())return false;
    // Enter the first gallery rather than appearing inside its support floor.
    const glm::ivec3 base{origin.x-12,origin.y-2,origin.z-64};
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(layout.blocks.size());
    for(const Mine_Block& b:layout.blocks)
        writes.emplace_back(base+glm::ivec3{b.x,b.y,b.z},b.type);
    std::vector<glm::ivec3> changed;
    changed.reserve(writes.size());
    m_chunk_manager_ptr->set_blocks_world_batch(writes,changed);
    // Command-created chests are not natural region sites; seed their
    // persistent Block_Entity immediately instead of waiting for site lookup.
    for(const Mine_Block& chest:layout.chests){
        const auto pos=base+glm::ivec3{chest.x,chest.y,chest.z};
        if(m_chunk_manager_ptr->get_block_world(pos.x,pos.y,pos.z)!=Block_Types::Chest)continue;
        if(auto* entity=m_chunk_manager_ptr->get_block_entity(pos.x,pos.y,pos.z))
            Mine_Loot::fill(*entity,seed,pos.x,pos.y,pos.z);
    }
    return !changed.empty();
}

bool Game::build_temple(const glm::ivec3& origin,std::uint32_t seed,bool ruin){
    if(!m_chunk_manager_ptr)return false;
    const Temple_Layout layout=make_temple_layout(seed,ruin);
    if(layout.blocks.empty())return false;
    // The player stands on the approach terrace, one block above its floor.
    const glm::ivec3 base{origin.x-24,origin.y-6,origin.z-40};
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(layout.blocks.size());
    for(const Temple_Block& b:layout.blocks)
        writes.emplace_back(base+glm::ivec3{b.x,b.y,b.z},b.type);
    std::vector<glm::ivec3> changed;
    changed.reserve(writes.size());
    m_chunk_manager_ptr->set_blocks_world_batch(writes,changed);
    for(const Temple_Block& chest:layout.chests){
        const auto pos=base+glm::ivec3{chest.x,chest.y,chest.z};
        if(m_chunk_manager_ptr->get_block_world(pos.x,pos.y,pos.z)!=Block_Types::Chest)continue;
        if(auto* entity=m_chunk_manager_ptr->get_block_entity(pos.x,pos.y,pos.z))
            Temple_Loot::fill(*entity,seed,pos.x,pos.y,pos.z);
    }
    return !changed.empty();
}

bool Game::build_ocean(const glm::ivec3& origin,std::uint32_t seed,bool ruin){
    if(!m_chunk_manager_ptr)return false;
    const Ocean_Layout layout=make_ocean_layout(seed,ruin);
    if(layout.blocks.empty())return false;
    // Player stands just beyond the southern approach to the sunken complex.
    const glm::ivec3 base{origin.x-24,origin.y-6,origin.z-44};
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(layout.blocks.size());
    for(const Ocean_Block& b:layout.blocks)
        writes.emplace_back(base+glm::ivec3{b.x,b.y,b.z},b.type);
    std::vector<glm::ivec3> changed;
    changed.reserve(writes.size());
    m_chunk_manager_ptr->set_blocks_world_batch(writes,changed);
    for(const Ocean_Block& chest:layout.chests){
        const auto pos=base+glm::ivec3{chest.x,chest.y,chest.z};
        if(m_chunk_manager_ptr->get_block_world(pos.x,pos.y,pos.z)!=Block_Types::Chest)continue;
        if(auto* entity=m_chunk_manager_ptr->get_block_entity(pos.x,pos.y,pos.z))
            Ocean_Loot::fill(*entity,seed,pos.x,pos.y,pos.z);
    }
    return !changed.empty();
}

bool Game::build_fortress(const glm::ivec3& origin,std::uint32_t seed,bool ruined){
    if(!m_chunk_manager_ptr)return false;
    const Fortress_Layout layout=make_fortress_layout(seed,ruined);
    if(layout.blocks.empty())return false;
    // Player stands just beyond the southern approach to the sunken complex.
    const glm::ivec3 base{origin.x-32,origin.y-7,origin.z-62};
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(layout.blocks.size());
    for(const Fortress_Block& b:layout.blocks)
        writes.emplace_back(base+glm::ivec3{b.x,b.y,b.z},b.type);
    std::vector<glm::ivec3> changed;
    changed.reserve(writes.size());
    m_chunk_manager_ptr->set_blocks_world_batch(writes,changed);
    for(const Fortress_Block& chest:layout.chests){
        const auto pos=base+glm::ivec3{chest.x,chest.y,chest.z};
        if(m_chunk_manager_ptr->get_block_world(pos.x,pos.y,pos.z)!=Block_Types::Chest)continue;
        if(auto* entity=m_chunk_manager_ptr->get_block_entity(pos.x,pos.y,pos.z))
            Fortress_Loot::fill(*entity,seed,pos.x,pos.y,pos.z);
    }
    return !changed.empty();
}

void Game::detonate(const glm::ivec3& center, float radius) {
    m_audio.play(Audio::Sound::Boom,glm::vec3(center)+glm::vec3(.5f),1.f,5);
    std::vector<glm::ivec3> chain;
    const auto removed=m_block_interaction_ptr->explode(center, radius, *m_chunk_manager_ptr, *m_renderer_ptr,chain);
    for(const auto& p:removed)m_falling_blocks.notify(p); // collapse newly unsupported sand/gravel
    for(const auto& p:chain)m_tnt.arm(p,m_tick.current_tick(),3);
    const glm::vec3 c = glm::vec3(center) + glm::vec3(0.5f);
    const float reach = radius * 2.0f;
    constexpr float k_max_damage = 14.0f;
    m_mobs.damage_in_radius(c, reach, k_max_damage);
    const float d = glm::distance(m_player_ptr->get_position(), c);
    if (m_game_mode==Game_Mode::Survival && !m_spectator && d < reach) {
        m_player_ptr->take_damage(static_cast<int>(std::ceil(k_max_damage * (1.0f - d / reach))));
    }
}

std::filesystem::path Game::dimension_data_file(const char* basename) const {
    const std::string suffix = m_world_settings.dimension == "overworld" ? "" :
                                ("_" + m_world_settings.dimension);
    return m_world_file.get_path().parent_path() / (std::string(basename) + suffix + ".txt");
}

void Game::load_dimension_fire() {
    m_fire.clear();
    m_tnt.clear();
    m_falling_blocks.clear();
    std::ifstream fires(dimension_data_file("fires"));
    if (fires) m_fire.load(fires);
    m_fire_damage_timer = 0.f;
}

void Game::remember_touched_nether_portal(const glm::ivec3& cell) {
    if (!m_chunk_manager_ptr) return;
    auto is_portal = [this](int x, int y, int z) {
        return m_chunk_manager_ptr->get_block_world(x, y, z) == Block_Types::Nether_Portal;
    };
    int bottom_y = cell.y;
    while (bottom_y > Config::world_min_y && is_portal(cell.x, bottom_y - 1, cell.z)) --bottom_y;
    bool along_z = is_portal(cell.x, bottom_y, cell.z + 1) ||
                   is_portal(cell.x, bottom_y, cell.z - 1);
    int inner_x = cell.x, inner_z = cell.z;
    if (along_z) {
        if (is_portal(cell.x, bottom_y, cell.z - 1)) --inner_z;
    } else if (is_portal(cell.x - 1, bottom_y, cell.z)) --inner_x;
    m_portal_links.remember({m_world_settings.dimension,
                             glm::ivec3(inner_x, bottom_y - 1, inner_z), along_z, false});
}

void Game::load_dimension_positions() {
    m_dimension_positions.clear();
    m_portal_links.clear();
    m_portal_exit_lock = false;
    m_destination_site_to_validate.reset();
    {
        std::ifstream portals(m_world_file.get_path().parent_path() / "portal_sites.txt");
        if (portals) m_portal_links.load(portals);
    }
    std::ifstream file(m_world_file.get_path().parent_path() / "dimension_positions.txt");
    std::string name;
    glm::vec3 pos{};
    while (file >> std::quoted(name) >> pos.x >> pos.y >> pos.z) {
        if (find_dimension_info(name) && std::isfinite(pos.x) && std::isfinite(pos.y) &&
            std::isfinite(pos.z)) m_dimension_positions[name] = pos;
    }
}

void Game::save_dimension_positions() const {
    const auto final = m_world_file.get_path().parent_path() / "dimension_positions.txt";
    const auto temp = final.string() + ".tmp";
    {
        std::ofstream file(temp, std::ios::trunc);
        if (!file) return;
        file << std::setprecision(std::numeric_limits<float>::max_digits10);
        for (const auto& [name, pos] : m_dimension_positions)
            file << std::quoted(name) << ' ' << pos.x << ' ' << pos.y << ' ' << pos.z << '\n';
        if (!file) return;
    }
    std::error_code error;
    std::filesystem::rename(temp, final, error);
    if (error) { // Windows rename may require removing an existing destination.
        std::filesystem::remove(final, error);
        std::filesystem::rename(temp, final, error);
    }
}

bool Game::switch_dimension(const std::string& requested_name, bool via_portal) {
    const Dimension_Info* destination = find_dimension_info(requested_name);
    if (!destination || !m_player_ptr || !m_chunk_manager_ptr) return false;
    // Preserve internal IDs for saved portals/chunks/positions, even for /portal rift.
    const std::string name = destination->name;
    if (m_world_settings.dimension == name) return true;
    const glm::vec3 departure = m_player_ptr->get_position();
    const Dimension_Info& source = get_dimension_info(dimension_from_name(m_world_settings.dimension));
    const bool end_exit = via_portal && source.terrain == Terrain_Mode::End &&
                          destination->terrain != Terrain_Mode::End;
    const glm::vec3 mapped(departure.x * source.coordinate_scale / destination->coordinate_scale,
                           static_cast<float>(destination->spawn_height),
                           departure.z * source.coordinate_scale / destination->coordinate_scale);
    const Portal_Site* candidate = nullptr;
    if (via_portal && !end_exit) {
        const bool end_portal = destination->terrain == Terrain_Mode::End;
        const float seek_x = end_portal ? 8.f : mapped.x;
        const float seek_z = end_portal ? 8.f : mapped.z;
        candidate = m_portal_links.nearest(name, seek_x, seek_z, end_portal,
                                            destination->terrain == Terrain_Mode::Nether ? 32.f : 128.f);
    }
    const std::optional<Portal_Site> linked = candidate ? std::optional<Portal_Site>(*candidate) : std::nullopt;
    const auto saved = m_dimension_positions.find(name);
    const bool restore_saved = !via_portal && saved != m_dimension_positions.end();
    const glm::vec3 intended = restore_saved ? saved->second :
        linked ? Portal_Link_Registry::entry_position(*linked) :
        destination->terrain == Terrain_Mode::End ? glm::vec3(8.f, 70.f, 8.f) : mapped;

    LOG_INFO("Dimension switch " + m_world_settings.dimension + " -> " + name + ": saving source");
    // Переносим лишь следующих питомцев у портала; стоящие на месте остаются в исходном мире.
    if(via_portal && m_mobs.is_riding())apply_mob_result(m_mobs.dismount(false,mob_view(),Mob_Blocked_Fn{}));
    auto travelling_pets = via_portal ? m_mobs.take_portal_companions(departure) : Mobs_Update::Portal_Companions{};
    save_world();
    m_minimap.reset();m_minimap_entities.clear();
    m_world_settings.dimension = name;
    m_pending_portal_type.clear();
    m_pending_command_portal_type.clear();
    m_player_ptr->set_position(intended);
    reload_world(m_generation_folder);
    // reload_world chooses a safe generated floor for new portals. Existing
    // anchors and admin jumps instead restore their exact recorded position.
    const glm::vec3 landing = end_exit ? m_spawn_position :
        (linked || restore_saved) ? intended : m_player_ptr->get_position();
    teleport_player(landing);
    if(via_portal && !travelling_pets.empty())
        m_mobs.place_portal_companions(travelling_pets,landing,*m_chunk_manager_ptr);
    if(via_portal)m_audio.play(Audio::Sound::Portal,glm::vec3(0),.8f,3,true);
    m_portal_contact_time = 0.f;
    m_portal_cooldown = 2.f;
    m_portal_exit_lock = via_portal;
    m_destination_site_to_validate = linked;
    m_dimension_landing = true;

    // Never place a second portal next to an already linked entrance.
    // Nether -> Overworld, End -> Overworld and repeat visits all reuse it.
    if (via_portal && !end_exit && !linked) {
        m_pending_portal_type = destination->terrain == Terrain_Mode::End ? "end" : "nether";
        glm::vec3 front = m_camera_ptr->get_front();
        front.y = 0.f;
        const float len = glm::length(front);
        front = len > .001f ? front / len : glm::vec3(0.f, 0.f, -1.f);
        const glm::vec3 anchor = landing + front * 6.f;
        m_pending_portal_origin = glm::ivec3(static_cast<int>(std::floor(anchor.x)),
            static_cast<int>(std::floor(landing.y)) - 1,
            static_cast<int>(std::floor(anchor.z)));
        m_pending_portal_along_z = m_pending_portal_type == "nether" &&
                                   std::abs(front.x) > std::abs(front.z);
        m_pending_portal_delay = 1.0f;
    }
    save_world(false);
    LOG_INFO("Dimension switch: completed " + name +
             (linked ? " (existing portal)" : end_exit ? " (world spawn)" : ""));
    return true;
}

bool Game::construct_portal_at(const std::string& type, const glm::ivec3& origin, bool along_z) {
    if (!m_chunk_manager_ptr || (type != "nether" && type != "end")) return false;
    const auto kind = type == "nether" ? Portal_Placement::Kind::Nether : Portal_Placement::Kind::End;
    const auto plane = along_z ? Portal_Placement::Plane::Along_Z : Portal_Placement::Plane::Along_X;
    const Portal_Placement::Position pos{origin.x, origin.y, origin.z};

    // A chunk may still be streaming. Never write the first blocks until ALL cells
    // of the portal, including the End support pad, are available and within bounds.
    bool ready = true;
    Portal_Placement::for_each_cell(kind, pos, plane, [&](const Portal_Placement::Cell& cell) {
        if (!ready) return;
        const int x = cell.pos.x, y = cell.pos.y, z = cell.pos.z;
        if (y < Config::world_min_y || y > Config::world_max_y) { ready = false; return; }
        const int cx = Math_Helpers::floor_div(x, Config::chunk_size);
        const int cy = Math_Helpers::floor_div(y, Config::chunk_height);
        const int cz = Math_Helpers::floor_div(z, Config::chunk_size);
        ready = m_chunk_manager_ptr->get_chunk(cx, cy, cz) != nullptr;
    });
    if (!ready) return false;

    // Apply the entire frame as one batch. The old per-cell path performed a
    // complete block-light BFS and queued disk writes for EACH of the 20/34
    // blocks, potentially stalling the game on the first End arrival.
    std::vector<std::pair<glm::ivec3, Block_Types>> writes;
    writes.reserve(kind == Portal_Placement::Kind::Nether ? 20 : 34);
    Portal_Placement::for_each_cell(kind, pos, plane, [&](const Portal_Placement::Cell& cell) {
        Block_Types block = Block_Types::Air;
        if (kind == Portal_Placement::Kind::Nether)
            block = cell.rim ? Block_Types::Obsidian : Block_Types::Nether_Portal;
        else if (cell.support)
            block = Block_Types::End_Stone;
        else
            block = cell.rim ? Block_Types::End_Portal_Frame_Filled : Block_Types::End_Portal;
        writes.emplace_back(glm::ivec3(cell.pos.x, cell.pos.y, cell.pos.z), block);
    });
    std::vector<glm::ivec3> changed;
    changed.reserve(writes.size());
    m_chunk_manager_ptr->set_blocks_world_batch(writes, changed);
    const bool built = changed.size() == writes.size();
    if (built) m_portal_links.remember({m_world_settings.dimension, origin, along_z,
                                       kind == Portal_Placement::Kind::End});
    return built;
}

bool Game::build_portal(const std::string& requested_type) {
    const std::string type = (requested_type == "rift" || requested_type == "разлом")
        ? "end" : requested_type;
    if (!m_player_ptr || !m_camera_ptr || !m_chunk_manager_ptr ||
        (type != "nether" && type != "end")) return false;

    const glm::vec3 p = m_player_ptr->get_position();
    glm::vec3 forward = m_camera_ptr->get_front();
    forward.y = 0.f;
    const float len = glm::length(forward);
    if (len > 0.001f) forward /= len;
    else forward = glm::vec3(0.f, 0.f, -1.f);
    // Place the structure in front of the player, not invariably on +X where
    // it might be behind the camera or viewed edge-on.
    const glm::vec3 target = p + forward * 6.f;
    const glm::ivec3 at(static_cast<int>(std::floor(target.x)),
                         static_cast<int>(std::floor(p.y)) - 1,
                         static_cast<int>(std::floor(target.z)));
    const bool along_z = (type == "nether" && std::abs(forward.x) > std::abs(forward.z));
    const int bottom = at.y - (type == "end" ? 1 : 0);
    const int top = at.y + (type == "nether" ? 4 : 0);
    if (bottom < Config::world_min_y || top > Config::world_max_y) return false;

    if (construct_portal_at(type, at, along_z)) {
        m_pending_command_portal_type.clear();
        return true;
    }
    // The command should not fail simply because one neighbor is still streaming.
    // Reattempt on game ticks, after Chunk_Manager collects completed chunks.
    m_pending_command_portal_type = type;
    m_pending_command_portal_origin = at;
    m_pending_command_portal_along_z = along_z;
    return true;
}

namespace {
std::optional<Block_Types> portal_resident_block(Chunk_Manager& chunks,glm::ivec3 p) {
    if(p.y<Config::world_min_y || p.y>Config::world_max_y) return {};
    const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
    const Chunk* chunk=chunks.get_chunk(c.x,c.y,c.z);
    if(!chunk) return {};
    return chunk->get_block(p.x-c.x*Config::chunk_size,p.y-c.y*Config::chunk_height,p.z-c.z*Config::chunk_size);
}
}

bool Game::ignite_nether_portal() {
    if(!m_player_ptr || !m_chunk_manager_ptr) return false;
    auto read=[this](glm::ivec3 p){return portal_resident_block(*m_chunk_manager_ptr,p);};
    const auto f=Portal_Ignition::nearby(glm::ivec3(glm::floor(m_player_ptr->get_position())),read);
    if(!f) return false;
    return activate_nether_frame(f->start,f->along_z);
}

bool Game::ignite_targeted_nether_portal(const glm::ivec3& clicked,const glm::ivec3& place) {
    if(!m_chunk_manager_ptr) return false;
    auto read=[this](glm::ivec3 p){return portal_resident_block(*m_chunk_manager_ptr,p);};
    const auto f=Portal_Ignition::targeted(clicked,place,read);
    return f && activate_nether_frame(f->start,f->along_z);
}

bool Game::activate_nether_frame(const glm::ivec3& start,bool along_z) {
    const Portal_Ignition::Frame f{start,along_z};
    auto read=[this](glm::ivec3 p){return portal_resident_block(*m_chunk_manager_ptr,p);};
    if(!Portal_Ignition::valid(f,read)) return false;
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(6);
    for(int y=1;y<=3;++y) for(int x=1;x<=2;++x)
        if(read(f.cell(x,y))!=Block_Types::Nether_Portal) writes.emplace_back(f.cell(x,y),Block_Types::Nether_Portal);
    std::vector<glm::ivec3> changed;
    changed.reserve(writes.size());
    m_chunk_manager_ptr->set_blocks_world_batch(writes,changed);
    if(changed.size()!=writes.size()) return false;
    m_portal_links.remember({m_world_settings.dimension,f.cell(1,0),along_z,false});
    return true;
}

// 12 side frames are mandatory; the four corners are optional (legacy 16-frame
// structures remain valid). Consume an eye only when its own frame was filled.
bool Game::insert_ender_eye(const glm::ivec3& clicked) {
    if(!m_chunk_manager_ptr) return false;
    auto read=[this](glm::ivec3 p){return portal_resident_block(*m_chunk_manager_ptr,p);};
    if(read(clicked)!=Block_Types::End_Portal_Frame) return false;
    if(!set_block_at(clicked.x,clicked.y,clicked.z,Block_Types::End_Portal_Frame_Filled)) return false;
    for(int dx=-2;dx<=2;++dx) for(int dz=-2;dz<=2;++dz) {
        if(std::max(std::abs(dx),std::abs(dz))!=2) continue;
        const glm::ivec3 center=clicked+glm::ivec3(dx,0,dz);
        if(!Portal_Ignition::end_ready(center,read)) continue;
        std::vector<std::pair<glm::ivec3,Block_Types>> writes;
        writes.reserve(9);
        for(int z=-1;z<=1;++z) for(int x=-1;x<=1;++x) {
            const auto p=center+glm::ivec3(x,0,z);
            if(read(p)!=Block_Types::End_Portal) writes.emplace_back(p,Block_Types::End_Portal);
        }
        std::vector<glm::ivec3> changed;
        changed.reserve(writes.size());
        m_chunk_manager_ptr->set_blocks_world_batch(writes,changed);
        if(changed.size()==writes.size()) push_chat_message("Rift portal activated");
        return true;
    }
    return true;
}

// Legacy saves can have active portals created before portal_sites.txt existed.
// Search ONLY loaded chunks near the arrival position before constructing a new frame.
bool Game::reuse_loaded_portal() {
    if (!m_chunk_manager_ptr || m_pending_portal_type.empty()) return false;
    const glm::ivec3 landing(glm::floor(m_player_ptr->get_position()));
    const Block_Types target = m_pending_portal_type == "end"
        ? Block_Types::End_Portal : Block_Types::Nether_Portal;
    constexpr int radius = 24;
    for (int dy = -36; dy <= 36; ++dy) {
        const int y = landing.y + dy;
        if (y < Config::world_min_y || y > Config::world_max_y) continue;
        for (int dz = -radius; dz <= radius; ++dz)
            for (int dx = -radius; dx <= radius; ++dx) {
                const glm::ivec3 cell = landing + glm::ivec3(dx, dy, dz);
                if (!m_chunk_manager_ptr->get_chunk(
                    Math_Helpers::floor_div(cell.x, Config::chunk_size),
                    Math_Helpers::floor_div(cell.y, Config::chunk_height),
                    Math_Helpers::floor_div(cell.z, Config::chunk_size))) continue;
                if (m_chunk_manager_ptr->get_block_world(cell.x, cell.y, cell.z) != target) continue;
                if (target == Block_Types::Nether_Portal) remember_touched_nether_portal(cell);
                else m_portal_links.remember({m_world_settings.dimension, cell, false, true});
                const Portal_Site* site = m_portal_links.nearest(m_world_settings.dimension,
                    static_cast<float>(cell.x), static_cast<float>(cell.z),
                    target == Block_Types::End_Portal, 4.f);
                if (!site) return false;
                const glm::vec3 entry = Portal_Link_Registry::entry_position(*site);
                m_pending_portal_type.clear();
                teleport_player(entry);
                m_portal_exit_lock = true;
                m_portal_cooldown = 2.f;
                m_dimension_landing = true;
                return true;
            }
    }
    return false;
}

void Game::tick_portal_travel(float dt) {
    if (!m_player_ptr || !m_chunk_manager_ptr) return;
    m_portal_cooldown = std::max(0.f, m_portal_cooldown - dt);
    if (!m_pending_command_portal_type.empty() &&
        construct_portal_at(m_pending_command_portal_type, m_pending_command_portal_origin,
                            m_pending_command_portal_along_z)) {
        push_chat_message("Portal built: " + m_pending_command_portal_type);
        m_pending_command_portal_type.clear();
    }
    if (m_dimension_landing) { m_portal_cooldown = 2.f; return; }
    if (m_destination_site_to_validate) {
        const Portal_Site site = *m_destination_site_to_validate;
        const glm::ivec3 cell = site.origin + glm::ivec3(0, site.end_portal ? 0 : 1, 0);
        if (!m_chunk_manager_ptr->get_chunk(
                Math_Helpers::floor_div(cell.x, Config::chunk_size),
                Math_Helpers::floor_div(cell.y, Config::chunk_height),
                Math_Helpers::floor_div(cell.z, Config::chunk_size))) return;
        m_destination_site_to_validate.reset();
        const Block_Types expected = site.end_portal ? Block_Types::End_Portal : Block_Types::Nether_Portal;
        if (m_chunk_manager_ptr->get_block_world(cell.x, cell.y, cell.z) != expected) {
            // The original portal was broken. Forget the stale anchor and fall
            // back to the local safe surface before scheduling a replacement.
            m_portal_links.forget(site);
            int x = site.origin.x, z = site.origin.z;
            const int safe_y = m_world_generator->find_spawn_surface(x, z) + 2;
            const glm::vec3 safe(static_cast<float>(x), static_cast<float>(safe_y), static_cast<float>(z));
            teleport_player(safe);
            m_pending_portal_type = site.end_portal ? "end" : "nether";
            m_pending_portal_origin = glm::ivec3(x + 6, safe_y - 1, z);
            m_pending_portal_along_z = false;
            m_pending_portal_delay = 1.f;
            m_dimension_landing = true;
            return;
        }
    }
    if (!m_pending_portal_type.empty()) {
        m_pending_portal_delay -= dt;
        if (m_pending_portal_delay <= 0.f) {
            if (!reuse_loaded_portal() &&
                construct_portal_at(m_pending_portal_type, m_pending_portal_origin,
                                    m_pending_portal_along_z)) {
                m_pending_portal_type.clear();
            }
            m_pending_portal_delay = 0.5f;
        }
    }

    const glm::ivec3 p(glm::floor(m_player_ptr->get_position()));
    Block_Types portal = Block_Types::Air;
    glm::ivec3 portal_cell = p;
    for (int dy = -1; dy <= 1; ++dy) {
        const Block_Types b = m_chunk_manager_ptr->get_block_world(p.x, p.y + dy, p.z);
        if (b == Block_Types::Nether_Portal || b == Block_Types::End_Portal) {
            portal = b;
            portal_cell.y += dy;
            break;
        }
    }
    if (portal == Block_Types::Air) {
        m_portal_exit_lock = false;
        m_portal_contact_time = 0.f;
        return;
    }
    if (m_portal_exit_lock || m_portal_cooldown > 0.f) {
        m_portal_contact_time = 0.f;
        return;
    }
    if(m_portal_contact_time==0.f)m_audio.play(Audio::Sound::Portal,glm::vec3(portal_cell)+glm::vec3(.5f),.8f,3);
    m_portal_contact_time += dt;
    if (m_portal_contact_time < 0.8f) return;
    if (portal == Block_Types::Nether_Portal) remember_touched_nether_portal(portal_cell);
    const std::string source = m_world_settings.dimension;
    const std::string destination = portal == Block_Types::Nether_Portal
        ? (source == "nether" ? "overworld" : "nether")
        : (source == "end" ? "overworld" : "end");
    if (switch_dimension(destination, true))
        push_chat_message("Dimension: " + std::string(get_dimension_info(dimension_from_name(destination)).display_name));
}

bool Game::set_block_at(int x, int y, int z, Block_Types type) {
    const bool ok = m_chunk_manager_ptr->set_block_world(x, y, z, type);
    if(ok)m_falling_blocks.notify({x,y,z});
    // Росток, поставленный командой, тоже должен расти (как посаженный игроком).
    if (ok && m_crops_ptr && Crop_Manager::is_crop_block(type) && Crop_Manager::stage_of(type) == 0) {
        m_crops_ptr->plant(glm::ivec3(x, y, z), Crop_Manager::kind_of(type));
    }
    if (ok && m_saplings_ptr && Sapling_Manager::is_sapling(type)) {
        m_saplings_ptr->plant(glm::ivec3(x, y, z), type);
    }
    return ok;
}


// Саженец того же вида, что и листва; Air — если блок не листва.
static Block_Types Game_Leaf_Sapling(Block_Types leaves) {
    switch (leaves) {
        case Block_Types::Oak_Leaf:       return Block_Types::Oak_Sapling;
        case Block_Types::Birch_Leaves:   return Block_Types::Birch_Sapling;
        case Block_Types::Spruce_Leaves:  return Block_Types::Spruce_Sapling;
        case Block_Types::Jungle_Leaves:  return Block_Types::Jungle_Sapling;
        case Block_Types::Acacia_Leaves:  return Block_Types::Acacia_Sapling;
        case Block_Types::Slimewood_Leaves: return Block_Types::Slimewood_Sapling;
        default:                          return Block_Types::Air;
    }
}

// Листва дерева: 5% дают саженец своего вида, 2% — палку; листва дуба ещё 1% даёт яблоко.
// Сама листва ничего не даёт.
void Game::handle_leaf_drops(const glm::ivec3& pos, Block_Types leaves) {
    static std::mt19937 s_rng(std::random_device{}());
    std::uniform_real_distribution<float> chance(0.0f, 1.0f);
    std::uniform_real_distribution<float> jitter(-1.2f, 1.2f);
    const glm::vec3 center(pos.x + 0.5f, pos.y + 0.3f, pos.z + 0.5f);
    auto drop = [&](Block_Types type) {
        m_dropped_items_ptr->spawn(Item_Stack{type, 1}, center,
                                   glm::vec3(jitter(s_rng), 3.0f, jitter(s_rng)));
    };
    if (chance(s_rng) < 0.05f) drop(Game_Leaf_Sapling(leaves));
    if (chance(s_rng) < 0.02f) drop(Block_Types::Stick);
    if (leaves == Block_Types::Oak_Leaf && chance(s_rng) < 0.01f) drop(Block_Types::Apple);
}

void Game::handle_crop_harvest(const glm::ivec3& pos, Block_Types crop_block) {
    static std::mt19937 s_rng(std::random_device{}());
    const bool mature = Crop_Manager::is_mature(crop_block);
    const auto kind = Crop_Manager::kind_of(crop_block);
    auto roll = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(s_rng); };
    const glm::vec3 center(pos.x + 0.5f, pos.y + 0.3f, pos.z + 0.5f);
    std::uniform_real_distribution<float> jitter(-1.2f, 1.2f);
    auto drop = [&](Block_Types type, int count) {
        if (count <= 0) return;
        m_dropped_items_ptr->spawn(Item_Stack{type, count}, center,
                                   glm::vec3(jitter(s_rng), 3.0f, jitter(s_rng)));
    };
    if (kind == Crop_Kind::Carrot || kind == Crop_Kind::Potato) {
        drop(kind == Crop_Kind::Carrot ? Block_Types::Carrot : Block_Types::Potato, mature ? roll(2, 4) : 1);
    } else if (mature) {
        drop(Block_Types::Wheat, 1);
        drop(Block_Types::Wheat_Seeds, roll(1, 3));
    } else {
        drop(Block_Types::Wheat_Seeds, 1);
    }

    // Дикая грядка исчезает вместе с собранным урожаем: на её месте снова трава.
    const Block_Types below = m_chunk_manager_ptr->get_block_world(pos.x, pos.y - 1, pos.z);
    if (below == Block_Types::Wild_Farmland) {
        if (m_chunk_manager_ptr->set_block_world(pos.x, pos.y - 1, pos.z, Block_Types::Grass)) {
            invalidate_block_mesh(pos.x, pos.y - 1, pos.z, *m_chunk_manager_ptr, *m_renderer_ptr);
        }
    }
}

int Game::clear_dropped_items() {
    const int removed = static_cast<int>(m_dropped_items_ptr->size());
    m_dropped_items_ptr->clear();
    return removed;
};
