#include "world/combat/Egg_Hatch.h"
#include "world/logic/Copper_Meter.h"
#include "world/structures/Beacon_Mesh.h"
#include "world/blocks/Record_Player.h"
#include "world/transport/Rail_Cart_Mesh.h"
#include "world/blocks/Sign_Visual.h"
#include "world/decoration/Armor_Stand_Mesh.h"
#include "world/decoration/Item_Frame_Mesh.h"
#include "world/crafting/Recipe_Book.h"
#include <bit>
#include "world/structures/Dungeon_Regions.h"
#include "core/game/Gameplay_Step_Dispatch.h"
#include "entities/effects/Environment_Damage.h"
#include "mobs/Effect_Particles.h"
#include "rendering/Torch_Particles.h"
#include <thread>
#include <stdexcept>
#include <system_error>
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
#include "world/storage/Diagnostic_Inventory_Edit.h"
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
#include "world/logic/Echo_Sensor.h"
#include "world/logic/Copper_Gates.h"
#include "world/logic/Copper_Assembler.h"
#include "world/logic/Copper_Wire_Visual.h"
#include "world/logic/Hopper.h"
#include "world/logic/Compost_Transfer.h"
#include "world/logic/Cauldron_Logic.h"
#include "world/logic/Dispenser_Flask.h"
#include "world/logic/Dispenser_Exchange.h"
#include "physics/Web_Contact.h"
#include "mobs/Animal_Lead_Mesh.h"
#include "entities/player/Milk_Use.h"
#include "world/fluids/Liquid_Bucket.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "mobs/village/Golem_Assembly.h"
#include "world/logic/Copper_Automation.h"
#include "utils/configs/Config_Items.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "rendering/Frustum.h"
#include "rendering/vulkan/streaming/MeshResidency.h"
#include <unordered_set>
#include <iostream>
#include <cmath>
#include <random>
#include <ctime>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "world/storage/Region_File.h"
#include "world/storage/Atomic_File.h"
#include "entities/effects/Status_Effects.h"
#include <optional>
#include <string_view>
#include <iomanip>
#include <limits>
#include <chrono>
#include <future>
#include <utility>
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


// Строка для F3: "Effects: Regeneration 1 (7s), Speed 2 (21s)". Пусто, если эффектов нет.
static std::string describe_effects(std::span<const Effect_Slot> effects) {
    if (effects.empty()) return {};
    std::string out = "Effects:";
    bool first = true;
    for (const Effect_Slot& slot : effects) {
        out += first ? " " : ", ";
        first = false;
        out += effect_name(slot.effect);
        out += " " + std::to_string(slot.amplifier + 1);
        out += " (" + std::to_string(static_cast<int>(std::ceil(slot.remaining))) + "s)";
    }
    return out;
}

namespace {
constexpr uint32_t kBetaGenerationAlgorithm = 6;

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
    : m_generation_folder("Classic")
    , m_is_running(false)
    , m_delta_time(0.0f)
    , m_last_frame_time(0.0f)
    , m_simulation_backend_policy(Simulation_Backend_Policy::from_environment(
          std::getenv("OPTICRAFT_EXPERIMENTAL_SIMULATION_THREAD"),
          std::getenv("OPTICRAFT_EXPERIMENTAL_VULKAN_SIMULATION_THREAD")))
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

    Mob_Model::open_gl_owner();
    m_input_ptr = std::make_unique<Input_Manager>(m_window_ptr->get_glfw_ptr());
    m_window_ptr->set_cursor_mode(GLFW_CURSOR_NORMAL);

    m_window_ptr->set_mouse_callback([this](double x, double y) {
        m_input_ptr->update_mouse(x, y);
    });

    m_window_ptr->set_key_callback([this](int key, int action, int) {
        if (m_input_ptr) m_input_ptr->record_key_event(key, action);
    });
    m_window_ptr->set_mouse_button_callback([this](int button, int action) {
        if (m_input_ptr) m_input_ptr->record_mouse_button_event(button, action);
    });
    m_window_ptr->set_focus_callback([this](bool focused) {
        if (!m_input_ptr) return;
        m_input_ptr->reset_mouse_tracking();
        if (!focused) {
            m_input_ptr->discard_pending_edges();
            m_input_ptr->cancel_pending_tick_input(m_camera_ptr
                ? Gameplay_Step_View::capture(*m_camera_ptr,*m_window_ptr).look
                : Simulation_Input_Inbox::Look_Basis{});
            m_gameplay_inputs.reset();
        }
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
            m_vulkan_post_capable=m_vulkan_game_mirror->supportsPostSettings();
            const auto capacity=m_vulkan_game_mirror->residentCapacity();
            m_vulkan_chunk_feed.setTrackedBudget(capacity);
            m_prepared_capacity.store(capacity,std::memory_order_release);
            m_vulkan_chunk_feed.setMeshKinds(m_vulkan_game_mirror->meshKinds());
            set_vulkan_chunk_sink(m_vulkan_game_mirror->uploadSink(),m_vulkan_game_mirror->evictSink(),
                                  m_vulkan_game_mirror->snapshotLeaseSink());
            m_hud_ptr->set_ui_sink([this](std::span<const Hud::Ui_Vertex> v,bool blocks){m_vulkan_game_mirror->submitUi(v,blocks);});
            m_vulkan_graphics_world.bindOwner();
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
    m_tick.enable_timing(std::getenv("OPTICRAFT_TICK_TELEMETRY") != nullptr);
    LOG_INFO("Game initialized successfully");
    return true;
}

void Game::run() {
    LOG_INFO("Starting game loop...");
    m_last_frame_time = glfwGetTime();
    const int test_stall_ms=[] {
        const char* value=std::getenv("OPTICRAFT_TEST_RENDER_STALL_MS");
        if (!value) return 0;
        char* end=nullptr;
        const long ms=std::strtol(value,&end,10);
        return end!=value && *end=='\0' && ms>0 && ms<=2000 ? static_cast<int>(ms):0;
    }();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    uint64_t lastVulkanPresented=0;
    const char* lossTestEnv=std::getenv("OPTICRAFT_TEST_DEVICE_LOSS");
    const bool lossTestEnabled=lossTestEnv && std::string_view(lossTestEnv)=="1";
    bool pending_loss_test=false;
    if(lossTestEnabled) LOG_INFO("[DeviceLossTest] F9 simulates device loss in a loaded Vulkan world");
    // GLFW and frame assembly remain on the frontend. The async Vulkan
    // driver lane owns the assembled frame until completion is observed.
    bool next_slot_ready=true; // initial present revalidates the Vulkan fence
    bool frame_was_submitted=false;
    // Present is acknowledged separately from the following worldgen/fence
    // work, so UI hit targets do not wait for an unrelated GPU operation.
    enum class Present_Result { Pending, Skipped, Presented };
    std::atomic<Present_Result> frame_present_result{Present_Result::Pending};
    double last_busy_input=glfwGetTime();
    std::unique_ptr<OptiCraft::Vulkan::VulkanFrameSubmissionWorker> submission_worker;
    if(m_vulkan_game_mirror && Simulation_Backend_Policy::enabled_by_default(
            std::getenv("OPTICRAFT_EXPERIMENTAL_VULKAN_SUBMISSION_THREAD"))){
        try {
            submission_worker=std::make_unique<OptiCraft::Vulkan::VulkanFrameSubmissionWorker>();
            m_async_vulkan_submission=true;
            LOG_INFO("[Vulkan] Asynchronous frame submission worker started");
        } catch(const std::system_error& e){
            LOG_WARN(std::string("[Vulkan] Frame submission worker unavailable: ")+e.what());
        }
    }
    m_vulkan_lifecycle_worker=submission_worker.get();
    struct Clear_Lifecycle_Worker {
        OptiCraft::Vulkan::VulkanFrameSubmissionWorker*& worker;
        ~Clear_Lifecycle_Worker(){worker=nullptr;}
    } clear_lifecycle_worker{m_vulkan_lifecycle_worker};
    auto commit_presented_input=[&]{
        if(!frame_was_submitted)return;
        const auto result=frame_present_result.load(std::memory_order_acquire);
        if(result==Present_Result::Pending)return;
        m_frame_input_targets.finish(result==Present_Result::Presented);
        frame_was_submitted=false;
    };
    auto recover_vulkan_render=[&](const std::exception& error){
        LOG_WARN(std::string("Vulkan frame failed, switching to OpenGL: ")+error.what());
        // tryFinish() already returned the failed job's ownership. Retain the
        // lane for reset/teardown; never resume gameplay during the barrier.
        frame_was_submitted=false;
        m_async_vulkan_submission=false;
        m_frame_input_targets.invalidate();
        switch_to_opengl();
        m_vulkan_lifecycle_worker=nullptr;
        submission_worker.reset();
        LOG_INFO("Vulkan recovery: OpenGL fallback selected");
        m_last_frame_time=glfwGetTime();
    };
#endif

    while (true) {
        // GLFW event delivery remains on the platform/main thread. Pump before
        // graphics work, including a possibly blocking Vulkan transition.
        { OC_ZONE("Frame head: window events"); m_window_ptr->poll_events(); }
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        // The busy frontend may consume this event before graphics hand-back.
        // Latch it now; injection itself belongs behind the owner barrier.
        if(lossTestEnabled && m_input_ptr->pending_key_press(GLFW_KEY_F9))
            pending_loss_test=true;
#endif
        // Accept test exit requests before starting a new frame, never after
        // queuing another potentially blocking present. Normal UI requests use
        // the same close_world checkpoint gate.
        if (const char* p = std::getenv("OPTICRAFT_EXIT_REQUEST"); p && *p) {
            std::error_code ec;
            if (std::filesystem::remove(p, ec)) request_exit();
        }
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if(submission_worker){
            bool graphics_idle=true;
            try{
                graphics_idle=submission_worker->tryFinish();
            }catch(const std::exception& error){
                if(m_simulation_worker.has_failed())break;
                recover_vulkan_render(error);
            }
            commit_presented_input();
            if(!graphics_idle){
                // All mutable backend work and world transitions remain
                // behind the hand-back. Input routing needs neither.
                const double time=glfwGetTime();
                if(time-last_busy_input>=0.004){
                    const float dt=static_cast<float>(std::clamp(time-last_busy_input,0.0,0.1));
                    last_busy_input=time;
                    if(!m_is_running || m_window_ptr->should_close()){
                        m_input_ptr->refresh_tick_levels(false);
                        m_simulation_worker.request_park();
                    }else if(!m_simulation_worker.has_failed() &&
                        m_simulation_worker.state()==Simulation_Worker::State::Running &&
                        !m_dimension_transition.pending() && !m_dimension_reload_incomplete &&
                        m_window_ptr->is_focused() && m_application_ptr->can_service_playing_while_presenting()){
                        m_input_ptr->update();
                        m_delta_time=dt;
                        m_application_ptr->service_playing_while_presenting(dt);
                    }else{
                        m_input_ptr->refresh_tick_levels(false);
                    }
                }
                submission_worker->waitForProgress(std::chrono::milliseconds(1));
                continue;
            }
        }
#endif
        // Never render or checkpoint a world after a failed simulation callback.
        if (m_simulation_worker.has_failed() || m_world_event_delivery_failed) {
            LOG_ERROR("Simulation failed; stopping without publishing a partial world");
            break;
        }
        if (!m_is_running || m_window_ptr->should_close()) {
            // Commit and close at a frame boundary; no second save on normal shutdown.
            if (close_world() || m_simulation_worker.has_failed()) break;
            if (m_world_event_delivery_failed) break;
            if (close_world_pending_events()) continue; // keep polling GLFW during delivery

            m_is_running = true;
            glfwSetWindowShouldClose(m_window_ptr->get_glfw_ptr(), GLFW_FALSE);
            LOG_ERROR("Close cancelled: world save failed; retry after fixing storage");
        }
        OC_ZONE("Frame");
        { OC_ZONE("Frame: input polling"); m_input_ptr->update(); }
        Mob_Model::drain_gl_retired();
        const double current_time = glfwGetTime();
        const double wall_delta = std::max(0.0, current_time - m_last_frame_time);
        m_sim_frame_delta = std::max(0.0, wall_delta - m_autosave_pause_seconds);
        m_autosave_pause_seconds=0.;
        const float raw_frame_delta = static_cast<float>(wall_delta);
        const float raw_frame_ms = raw_frame_delta * 1000.0f;
        m_last_raw_frame_ms = raw_frame_ms;
        m_delta_time = static_cast<float>(m_sim_frame_delta);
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
                const auto prepared=m_prepared_chunk_exchange.acquire();
                std::cout << "\r[FPSCOUNTER] FPS: " << static_cast<int>(m_current_fps)
                    << " | VK resident " << m_vulkan_game_mirror->residentCount() << '/' << m_vulkan_game_mirror->residentCapacity()
                    << " | prepared " << (prepared?prepared->chunks.size():0) << '/' << (prepared?prepared->selectionCapacity:0)
                    << " pending " << (prepared?prepared->pending:0)
                    << " | selected " << m_vulkan_chunk_feed.selectedCount() << " air skip " << m_vulkan_chunk_feed.remoteAirSkipped()
                    << " | light pilot/Q/recorded " << m_vulkan_chunk_feed.lightPilotSelected()
                    << '/' << m_vulkan_game_mirror->residentLightPending()
                    << '/' << m_vulkan_game_mirror->residentLightRecordedCores()
                    << " | upload Q " << m_vulkan_game_mirror->pendingUploads()
                    << " | voxel copy/fill/reuse/inline KiB " << (m_vulkan_game_mirror->uploadStats().copiedBytes/1024)
                    << '/' << (m_vulkan_game_mirror->uploadStats().filledBytes/1024)
                    << '/' << (m_vulkan_game_mirror->uploadStats().reusedBytes/1024)
                    << '/' << (m_vulkan_game_mirror->uploadStats().inlineBytes/1024)
                    << " | SPAN256 saved KiB " << (m_vulkan_game_mirror->uploadStats().spanBytesSaved/1024)
                    << " regions " << m_vulkan_game_mirror->uploadStats().spanPatchedRegions
                    << " full " << m_vulkan_game_mirror->uploadStats().spanFullFallbacks
                    << " overlay GPU KiB " << (m_vulkan_game_mirror->uploadStats().overlayReusedBytes/1024)
                    << " | voxel dense KiB " << (m_vulkan_game_mirror->denseVoxelBytes()/1024)
                    << " allocated KiB " << (m_vulkan_game_mirror->voxelAllocatedBytes()/1024)
                    << " grows " << m_vulkan_game_mirror->voxelGrowthCount()
                    << " shrinks " << m_vulkan_game_mirror->voxelShrinkCount()
                    << " migrated KiB " << (m_vulkan_game_mirror->uploadStats().migratedBytes/1024)
                    << " admission misses " << m_vulkan_game_mirror->voxelAdmissionMisses()
                    << " | meshes ready/nonzero/waiting/old/publish " << mesh.readyMeshes << '/' << mesh.nonemptyMeshes << '/' << mesh.awaitingMeshes << '/' << mesh.outdatedMeshes << '/' << mesh.pendingPublication
                    << " | unscheduled " << mesh.unscheduledMeshes
                    << " | mesh Q " << m_vulkan_game_mirror->pendingMeshes()
                    << " flight " << m_vulkan_game_mirror->inFlightMeshes()
                    << " | opaque cache " << mesh.opaqueCacheHits << " / overflow " << mesh.opaqueCacheOverflow
                    << " | fast mesh " << mesh.fastJobs << " fallback " << mesh.fastFallbacks
                    << " reserve miss " << mesh.fastReservationMisses << " mixed " << mesh.fastMixedJobs << " misc overflow " << mesh.fastMiscOverflow
                    << " | Count/Emit errors " << mesh.countEmitErrors << " requeued " << mesh.verificationRetries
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

            m_fps_update_timer = 0.0f;
            m_fps_frame_count = 0;
        }

#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        // Service world transitions even on menus or when the Vulkan frame slot
        // is busy. The simulation thread may be waiting for detach completion.
        if(m_vulkan_game_mirror)m_vulkan_graphics_world.pump();
#endif
        const double update_begin = glfwGetTime();
        {
            OC_ZONE("Frame: input and simulation");
            m_application_ptr->handle_input();
            m_application_ptr->update(m_delta_time);
            // All tick callbacks have unwound before replacing the world.
            // A failed Vulkan compute queue can report loss during update.
            // Keep a pending portal request until the renderer has recovered.
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
            const bool request_loss=std::exchange(pending_loss_test,false) ||
                m_input_ptr->is_key_pressed(GLFW_KEY_F9);
            if(lossTestEnabled && m_vulkan_game_mirror &&
               m_vulkan_game_mirror->worldgenRuntime().injectDebugDeviceLoss(
                   true,is_world_loaded(),request_loss)) {
                LOG_WARN("[DeviceLossTest] Injected VK_ERROR_DEVICE_LOST (synthetic; GPU is not reset)");
            }
            if(!m_vulkan_game_mirror || !m_vulkan_game_mirror->worldgenRuntime().deviceLost())
#endif
                process_dimension_transition();
            process_autosave();
        }
        if (m_simulation_worker.has_failed()) break;
        m_last_update_cpu_ms = static_cast<float>((glfwGetTime() - update_begin) * 1000.0);

        // UI may request exit in handle_input/update. Do not enter another
        // potentially blocking graphics command before the close checkpoint.
        if (!m_is_running || m_window_ptr->should_close()) continue;

        // Identical frontend-only stall for baseline and worker comparisons.
        // Never sleep in the worker; never stall menu/loading transitions.
        if (test_stall_ms && m_application_ptr->is_playing())
            std::this_thread::sleep_for(std::chrono::milliseconds(test_stall_ms));
        m_window_ptr->apply_pending_viewport();
        const double render_begin = glfwGetTime();
        m_frame_input_targets.begin();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        bool submit_async_frame=false,async_frame_ready=false;
        try {
            auto* mirror=m_vulkan_game_mirror.get();
            const bool ready=!mirror || (submission_worker ? next_slot_ready :
                mirror->worldgenRuntime().frameSlotReady());
            if (ready) {
                if (mirror) mirror->beginGameFrame();
#endif
                { OC_ZONE("Frame: render submission"); m_application_ptr->render(); }
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
            }
            if(mirror){
                const int width=m_window_ptr->get_width(),height=m_window_ptr->get_height();
                if(!m_is_running || m_window_ptr->should_close())continue;
                if(submission_worker){
                    submit_async_frame=true;
                    async_frame_ready=ready;
                }else{
                    const auto before=mirror->framesPresented();
                    if(ready)mirror->present(width,height,false);
                    mirror->pumpWorldgen();
                    mirror->worldgenRuntime().requireDeviceAvailable();
                    const bool presented=before!=mirror->framesPresented();
                    m_frame_input_targets.finish(presented);
                    if(!presented)std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            }
        } catch (const std::exception& error) {
            if (!m_vulkan_game_mirror) throw;
            if (m_simulation_worker.has_failed()) break;
            recover_vulkan_render(error);
            m_application_ptr->render();
        }
#endif
        m_last_render_cpu_ms = static_cast<float>((glfwGetTime() - render_begin) * 1000.0);
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        // Optional buffered measurements; disabled without an explicit path.
        static std::ofstream frameCsv([]{const char* p=std::getenv("OPTICRAFT_FRAME_CSV");return p?p:"";}());
        if(frameCsv && m_vulkan_game_mirror && is_world_loaded()){
            frameCsv << raw_frame_ms << ',' << m_last_update_cpu_ms << ',' << m_last_render_cpu_ms
                     << ',' << m_vulkan_game_mirror->gpuTimes()[0] << ',' << m_vulkan_game_mirror->lastMeshGpuMs()
                     << ',' << m_vulkan_game_mirror->residentCount() << ',' << m_vulkan_game_mirror->pendingUploads()
                     << ',' << m_vulkan_game_mirror->pendingMeshes() << ',' << m_vulkan_game_mirror->inFlightMeshes();
            const auto captured=m_prepared_chunk_exchange.acquire();
            for(size_t i=0;i<3;++i)frameCsv << ',' << (captured?captured->payloadBytes[i]:0);
            static auto lastBoundarySample=std::chrono::steady_clock::time_point{};
            static size_t boundaryBytes=0;
            const auto statsNow=std::chrono::steady_clock::now();
            if(statsNow-lastBoundarySample>=std::chrono::seconds(1)){
                boundaryBytes=m_vulkan_game_mirror->boundaryPayloadBytes();
                lastBoundarySample=statsNow;
            }
            frameCsv << ',' << (captured?captured->chunks.size():0)
                     << ',' << m_vulkan_game_mirror->voxelAllocatedBytes()
                     << ',' << m_vulkan_game_mirror->meshArenaBytes()
                     << ',' << boundaryBytes
                     << ',' << m_vulkan_game_mirror->streamRecordCpuMs()
                     << ',' << m_vulkan_game_mirror->streamUploadLimit() << '\n';
        }
#endif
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
            debug_command_world_ready()) {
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

        // A UI action may have requested exit during this frame. Do not issue
        // another present; the next loop iteration handles the checkpoint.
        if (!m_is_running || m_window_ptr->should_close()) continue;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if(submit_async_frame){
            auto* mirror=m_vulkan_game_mirror.get();
            auto* chunks=m_chunk_manager_ptr.get();
            const auto worldgen=(chunks && m_simulation_worker.state()==Simulation_Worker::State::Running)
                ? chunks->lend_vulkan_worldgen(submission_worker->driverId()) : std::nullopt;
            const int width=m_window_ptr->get_width(),height=m_window_ptr->get_height();
            last_busy_input=glfwGetTime();
            try {
                // No frontend user of the mirror after submit. All such access
                // is behind tryFinish(), including diagnostics and teardown.
                frame_present_result.store(Present_Result::Pending,std::memory_order_relaxed);
                submission_worker->submit([mirror,chunks,worldgen,width,height,async_frame_ready,&next_slot_ready,&frame_present_result]{
                    const auto before=mirror->framesPresented();
                    if(async_frame_ready)mirror->present(width,height,false);
                    frame_present_result.store(mirror->framesPresented()==before
                        ? Present_Result::Skipped : Present_Result::Presented,std::memory_order_release);
                    if(worldgen)chunks->pump_vulkan_worldgen(*worldgen);
                    mirror->pumpWorldgen();
                    mirror->worldgenRuntime().requireDeviceAvailable();
                    next_slot_ready=mirror->worldgenRuntime().frameSlotReady();
                });
                frame_was_submitted=true;
            }catch(const std::exception& error){
                if(m_simulation_worker.has_failed())break;
                recover_vulkan_render(error);
            }
            OC_FRAME_MARK;
            continue;
        }
#endif
        {
            OC_ZONE("Frame tail: GPU present (swap)");
            if(!m_window_ptr->is_vulkan()){
                double last_input=glfwGetTime();
                const bool presented=m_window_ptr->swap_buffers([&]{
                    // Only callbacks and the value-based input route may
                    // run without a GL context. Never render, transition,
                    // save, or destroy the window before the hand-back.
                    m_window_ptr->poll_events();
                    const double time=glfwGetTime();
                    if(time-last_input<0.004)return;
                    const float dt=static_cast<float>(std::clamp(time-last_input,0.0,0.1));
                    last_input=time;
                    if(!m_is_running || m_window_ptr->should_close()){
                        m_input_ptr->refresh_tick_levels(false);
                        m_simulation_worker.request_park();
                    }else if(!m_simulation_worker.has_failed() &&
                        m_simulation_worker.state()==Simulation_Worker::State::Running &&
                        !m_dimension_transition.pending() && !m_dimension_reload_incomplete &&
                        m_window_ptr->is_focused() && m_application_ptr->can_service_playing_while_presenting()){
                        m_input_ptr->update();
                        m_delta_time=dt;
                        m_application_ptr->service_playing_while_presenting(dt);
                    }else{
                        m_input_ptr->refresh_tick_levels(false);
                    }
                });
                m_frame_input_targets.finish(presented);
            }
        }
        OC_FRAME_MARK;
    }

    shutdown(); // GPU lifecycle can still borrow the joined-at-frame-boundary driver lane
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    m_vulkan_lifecycle_worker=nullptr;
    submission_worker.reset();
#endif
}

bool Game::minimap_panel_open() const {return m_minimap.panel!=Minimap::Panel::None;}

void Game::publish_panel_state() noexcept {
    m_frontend_panels.publish({inventory_panel_open(),is_container_open(),minimap_panel_open(),m_crypt_menu});
}
void Game::handle_minimap_panel(){
    using K=Minimap_Panel_Input::Key;
    Simulation_Ui_Action_Inbox::Action action;
    action.kind=Simulation_Ui_Action_Inbox::Kind::Minimap_Panel;
    auto key=[&](int glfw,K command){if(m_input_ptr->is_key_pressed(glfw))action.minimap.keys|=command;};
    key(GLFW_KEY_ESCAPE,K::Close);key(GLFW_KEY_U,K::Close);key(GLFW_KEY_F8,K::Close);
    key(GLFW_KEY_UP,K::Up);key(GLFW_KEY_DOWN,K::Down);key(GLFW_KEY_LEFT,K::Left);key(GLFW_KEY_RIGHT,K::Right);key(GLFW_KEY_ENTER,K::Enter);
    key(GLFW_KEY_TAB,K::Group);key(GLFW_KEY_S,K::Sort);key(GLFW_KEY_B,K::Add);key(GLFW_KEY_SPACE,K::Visible);key(GLFW_KEY_G,K::Global);
    key(GLFW_KEY_C,K::Color);key(GLFW_KEY_DELETE,K::Remove);key(GLFW_KEY_F2,K::Rename);key(GLFW_KEY_F3,K::Move);key(GLFW_KEY_F4,K::EditGroup);key(GLFW_KEY_F5,K::Symbol);
    action.minimap.scroll=m_input_ptr->get_scroll_delta();
    action.minimap.click=m_input_ptr->is_mouse_button_pressed(GLFW_MOUSE_BUTTON_LEFT);
    if(action.minimap.empty())return;
    const auto ticket=m_ui_actions.ticket();
    const auto size=get_window_size();const auto cursor=get_cursor_position();
    action.width=size.x;action.height=size.y;action.cursor_x=cursor.x;action.cursor_y=cursor.y;
    if(!m_frame_input_targets.shown().minimap||ticket.generation!=m_frame_input_targets.shown().minimap_generation)return;
    if(!action.minimap.pressed(K::Close)&&(action.width!=m_frame_input_targets.shown().minimap_width||action.height!=m_frame_input_targets.shown().minimap_height))return;
    if(!action.minimap.capture(*m_frame_input_targets.shown().minimap,action.width,action.height,action.cursor_x,action.cursor_y))return;
    if(m_ui_actions.post(ticket,std::move(action))==Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)
        LOG_WARN("Minimap panel input queue full");
}

void Game::apply_minimap_panel(const Simulation_Ui_Action_Inbox::Action& action){
    using K=Minimap_Panel_Input::Key;
    auto& m=m_minimap;const auto& input=action.minimap;
    auto key=[&](K k){return input.pressed(k);};
    if(m.panel==Minimap::Panel::None||!input.valid)return;
    const bool settings=m.panel==Minimap::Panel::Settings;
    if(settings!=input.settings)return;
    auto finish=[&](bool save,std::optional<std::string> draft={}){
        Simulation_Ui_Action_Inbox::Frontend_Effect effect;
        effect.save_options=save;effect.chat_draft=std::move(draft);
        if(save){std::ostringstream out;m.write_options(out);effect.minimap_options=out.str();}
        m.panel=Minimap::Panel::None;m_ui_actions.reset_session();
        m_ui_actions.publish_effect(std::move(effect));
    };
    if(key(K::Close)){finish(true);return;}
    const auto p=m_player_ptr->get_position();
    const auto ordered=settings?std::vector<const Minimap::Marker*>{}:m.ordered_waypoints(p);
    if(!input.matches(settings,m.selection,ordered))return;
    if(settings){
        const int n=int(m.settings_lines().size());if(n<=0||n!=input.rows)return;
        if(input.clicked_same)m.adjust_setting(input.mouse_selection,1);
        m.selection=input.target;
        if(key(K::Left))m.adjust_setting(m.selection,-1);if(key(K::Right)||key(K::Enter))m.adjust_setting(m.selection,1);return;
    }
    // Changing list order and selecting a row require a fresh displayed list.
    if(key(K::Group)||key(K::Sort)){
        if(key(K::Group))m.cycle_group(1);if(key(K::Sort)){m.sort_order=(m.sort_order+1)%3;m.selection=0;}return;
    }
    if(key(K::Add)){m.add_waypoint(p);return;}
    const int n=int(ordered.size());if(!n){m.selection=0;return;}
    m.selection=input.target;
    const auto mark=*ordered[m.selection];
    if(key(K::Visible))m.edit_named(mark.name,[](auto& a){a.shown=!a.shown;});
    if(key(K::Global))m.edit_named(mark.name,[](auto& a){a.global=!a.global;});
    if(key(K::Color)){m.edit_named(mark.name,[](auto& a){constexpr uint32_t palette[]={0x55e5ed,0xe05aef,0xffda45,0xff5757,0x68da69,0xffffff};auto it=std::find(std::begin(palette),std::end(palette),a.color);a.color=it==std::end(palette)||++it==std::end(palette)?palette[0]:*it;});}
    if(key(K::Remove)){m.remove_named(mark.name);m.selection=std::max(0,m.selection-1);return;}
    if(key(K::Enter)&&m_game_mode==Game_Mode::Creative){std::ostringstream cmd;cmd<<"waypoint tp "<<std::quoted(mark.name);finish(false);run_command(cmd.str());return;}
    if(key(K::Rename)||key(K::Move)||key(K::EditGroup)||key(K::Symbol)){
        std::ostringstream cmd;
        if(key(K::Rename))cmd<<"/waypoint rename "<<std::quoted(mark.name)<<' ';
        else if(key(K::Move))cmd<<"/waypoint move "<<mark.pos.x<<' '<<mark.pos.y<<' '<<mark.pos.z<<' '<<std::quoted(mark.name);
        else if(key(K::EditGroup))cmd<<"/waypoint group "<<std::quoted(mark.group)<<' '<<std::quoted(mark.name);
        else cmd<<"/waypoint symbol "<<std::quoted(mark.symbol.empty()?"?":mark.symbol)<<' '<<std::quoted(mark.name);
        finish(false,cmd.str());
    }
}

void Game::handle_gameplay_input() {
    using K=Gameplay_Input_Inbox::Key;
    const auto ticket=m_gameplay_inputs.ticket();
    Gameplay_Input_Inbox::Frame frame;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F8)) frame.keys|=K::Settings;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_U)) frame.keys|=K::Waypoints;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_G)) frame.keys|=K::Grid;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_P)) frame.keys|=K::Circle;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_L)) frame.keys|=K::Labels;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_M)) frame.keys|=K::Map;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_I)) frame.keys|=K::ZoomOut;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_O)) frame.keys|=K::ZoomIn;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_Z)) frame.keys|=K::Enlarged;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_Y)) frame.keys|=K::Rotating;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_K)) frame.keys|=K::Radar;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_N)) frame.keys|=K::Mode;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_B)) frame.keys|=K::Add;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_J)) frame.keys|=K::Remove;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F1)) frame.keys|=K::CycleGame;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F3)) frame.keys|=K::Debug;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F4)) frame.keys|=K::Extended;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F10)) frame.keys|=K::AdvanceTime;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_LEFT_BRACKET)) frame.keys|=K::Previous;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_RIGHT_BRACKET)) frame.keys|=K::Next;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_F)) frame.keys|=K::Cargo;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_V)) frame.keys|=K::Swap_Offhand;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_SPACE)) frame.keys|=K::Jump;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_LEFT_SHIFT)) frame.keys|=K::Dismount;
    if (!frame.pressed(K::Settings) && !frame.pressed(K::Waypoints)) {
        auto mouse_delta=m_input_ptr->get_mouse_delta();
        m_camera_ptr->rotate(mouse_delta.x,mouse_delta.y);
        m_input_ptr->reset_mouse_delta();
    }
    frame.scroll=m_input_ptr->get_scroll_delta();
    for(int key=GLFW_KEY_1;key<=GLFW_KEY_9;++key) {
        if(m_input_ptr->is_key_pressed(key)){frame.slot=key-GLFW_KEY_1;break;}
    }
    const auto move=m_input_ptr->get_movement_input();
    frame.forward=move.forward; frame.strafe=move.strafe;
    frame.space_held=m_input_ptr->is_key_held(GLFW_KEY_SPACE);
    frame.ctrl_held=m_input_ptr->is_key_held(GLFW_KEY_LEFT_CONTROL);
    frame.ctrl_pressed=m_input_ptr->is_key_pressed(GLFW_KEY_LEFT_CONTROL);
    frame.ctrl_released=m_input_ptr->is_key_released(GLFW_KEY_LEFT_CONTROL);
    const auto front=m_camera_ptr->get_front(),right=m_camera_ptr->get_right();
    frame.look.front={front.x,front.y,front.z};frame.look.right={right.x,right.y,right.z};
    if(m_gameplay_inputs.post(ticket,frame)==Gameplay_Input_Inbox::Result::Full)
        LOG_WARN("Gameplay input queue is full; frame commands rejected");
}

bool Game::process_gameplay_frame_commands() {
    bool ride_jump=false,ride_sprint_toggle=false;
    for(std::size_t i=0;i<Gameplay_Input_Inbox::drain_budget;++i) {
        const auto packet=m_gameplay_inputs.take();
        if(!packet)break;
        if(!m_gameplay_inputs.current(packet->ticket))continue;
        if(apply_gameplay_frame_commands(packet->frame)) {
            // The newly opened UI owns subsequent input. Do not execute old
            // gameplay packets behind its opening packet.
            m_gameplay_inputs.reset();
            publish_panel_state();
            return true;
        }
        if (m_mobs.is_riding()) {
            ride_jump |= packet->frame.pressed(Gameplay_Input_Inbox::Jump);
            if (packet->frame.pressed(Gameplay_Input_Inbox::Dismount))m_mobs.request_dismount();
            ride_sprint_toggle |= packet->ctrl_released_after &&
                *packet->ctrl_released_after < Config::horse_sprint_tap_max_seconds;
        }
    }
    apply_ride_levels(ride_jump,ride_sprint_toggle);
    publish_panel_state();
    return false;
}

bool Game::apply_gameplay_frame_commands(const Gameplay_Input_Inbox::Frame& frame) {
    using K=Gameplay_Input_Inbox::Key;
    if (frame.pressed(K::Settings) || frame.pressed(K::Waypoints)) {
        m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);
        m_minimap.panel=frame.pressed(K::Settings)?Minimap::Panel::Settings:Minimap::Panel::Waypoints;
        m_minimap.selection=0;m_ui_actions.reset_session();return true;
    }
    if (frame.pressed(K::Grid)) m_minimap.grid=!m_minimap.grid;
    if (frame.pressed(K::Circle)) m_minimap.circle=!m_minimap.circle;
    if (frame.pressed(K::Labels)) m_minimap.world_labels=!m_minimap.world_labels;
    if (frame.pressed(K::Map)) m_minimap.enabled=!m_minimap.enabled;
    if (frame.pressed(K::ZoomOut)) m_minimap.zoom=std::max(0,m_minimap.zoom-1);
    if (frame.pressed(K::ZoomIn)) m_minimap.zoom=std::min(2,m_minimap.zoom+1);
    if (frame.pressed(K::Enlarged)) m_minimap.enlarged=!m_minimap.enlarged;
    if (frame.pressed(K::Rotating)) m_minimap.rotating=!m_minimap.rotating;
    if (frame.pressed(K::Radar)) m_minimap.radar=!m_minimap.radar;
    if (frame.pressed(K::Mode)) m_minimap.mode=static_cast<Minimap::Mode>((static_cast<int>(m_minimap.mode)+1)%3);
    
    if (frame.pressed(K::Add)) {m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);m_minimap.add_waypoint(m_player_ptr->get_position());}
    if (frame.pressed(K::Remove)) {m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);m_minimap.remove_nearest(m_player_ptr->get_position());}

    if (frame.pressed(K::CycleGame) && !m_mobs.is_riding()) {
        cycle_game_mode();
    }

    if (frame.pressed(K::Debug)) {
        m_show_debug_hud = !m_show_debug_hud;
    }

    // F4 — расширенный отладочный блок, работает только при открытом F3.
    if (m_show_debug_hud && frame.pressed(K::Extended)) {
        m_show_debug_extended = !m_show_debug_extended;
    }

    // F10 — только в debug-режиме (F3), по требованию: не хотим, чтобы обычный игрок
    // случайно перематывал время суток нажатием функциональной клавиши. 1 нажатие = 1 минута
    // игрового времени; при цикле в 20 минут 10 нажатий переводят день в ночь и наоборот.
    if (m_show_debug_hud && frame.pressed(K::AdvanceTime)) {
        m_day_night_cycle.advance(60.0f);
    }

    if(m_rail_carts.ridden()&&frame.pressed(K::Dismount))dismount_rail_cart(true);
    if(m_row_boats.ridden()&&frame.pressed(K::Dismount))dismount_row_boat(true);
    frame.apply_hotbar(*m_inventory_ptr);
    if(frame.pressed(K::Swap_Offhand)&&!m_spectator&&m_player_ptr->is_alive()){
        Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,
            [](Inventory& inv){inv.swap_offhand();});
        m_shield_guard.reset();
        m_audio.play(Audio::Sound::Equip,{},.55f,2,true);
    }

    if(m_mobs.riding_slime() && frame.pressed(K::Cargo)){
        auto cargo=m_mobs.ridden_cargo();
        if(cargo&&!cargo->slots.empty()){
            m_inventory_ptr->retry_container_return();
            if(!recover_detached_container_cursor()||m_inventory_ptr->has_pending_container_return()) {push_chat_message("Free inventory space or recover the previous cursor in inventory first.");return false;}
            m_carrier_cargo=std::move(cargo);m_ui_actions.reset_session();m_container_session.open(*m_carrier_cargo);m_open_container_paired=nullptr;
            m_mobs.clear_ride_input();m_block_interaction_ptr->cancel_actions();
            m_audio.play(Audio::Sound::Chest,{},.65f,2,true);return true;
        }
        push_chat_message("Attach a chest with right click first.");
    }
    return false;
}

void Game::apply_ride_levels(bool jump,bool sprint_toggle) {
    if (!m_mobs.is_riding()) {
        m_mobs.clear_ride_input();
        return;
    }
    const auto levels=m_gameplay_inputs.ride_levels();
    // S brakes a horse; it also steers a ridden slime. Held Ctrl and jump
    // control the slime's vertical movement.
    glm::vec3 front(levels.look.front[0],0.f,levels.look.front[2]);
    glm::vec3 right(levels.look.right[0],0.f,levels.look.right[2]);
    if (glm::length(front)>0.001f)front=glm::normalize(front);
    if (glm::length(right)>0.001f)right=glm::normalize(right);
    const bool slime=m_mobs.riding_slime();
    glm::vec3 wish=front*(slime?levels.forward:std::max(levels.forward,0.f))+right*levels.strafe;
    if (glm::length(wish)>0.001f)wish=glm::normalize(wish);
    Horse_Ride_Input ride;
    ride.wish_dir=wish;
    ride.throttle=levels.forward;
    ride.vertical=slime?float(levels.space_held)-float(levels.ctrl_held):0.f;
    ride.jump=jump;
    ride.sprint_toggle=sprint_toggle;
    ride.handbrake=levels.ctrl_held && levels.ctrl_held_seconds>=Config::horse_drift_hold_seconds;
    m_mobs.set_ride_input(ride);
}

void Game::set_gameplay_input_active(bool active) {
    m_frontend_input_active.store(active,std::memory_order_release);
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
    std::string display_name=stack.custom_name.empty()
        ? (stack.type==Block_Types::Mob_Name_Tag?tr("item.name_tag"):
           stack.type==Block_Types::Golden_Apple?tr("item.golden_apple"):
           stack.type==Block_Types::Enchanted_Golden_Apple?tr("item.enchanted_golden_apple"):
           stack.type==Block_Types::Iron_Bucket?tr("item.iron_bucket"):
           stack.type==Block_Types::Milk_Bucket?tr("item.milk_bucket"):
           stack.type==Block_Types::Water_Bucket?tr("item.water_bucket"):
           stack.type==Block_Types::Lava_Bucket?tr("item.lava_bucket"):
           stack.type==Block_Types::Cake?tr("item.cake"):
           stack.type==Block_Types::Pumpkin_Seeds?tr("item.pumpkin_seeds"):
           stack.type==Block_Types::Melon_Seeds?tr("item.melon_seeds"):
           stack.type==Block_Types::Pumpkin?tr("item.pumpkin"):
           stack.type==Block_Types::Melon?tr("item.melon"):
           stack.type==Block_Types::Melon_Slice?tr("item.melon_slice"):
           stack.type==Block_Types::Carved_Pumpkin?tr("item.carved_pumpkin"):
           stack.type==Block_Types::Pumpkin_Lantern?tr("item.pumpkin_lantern"):
           stack.type==Block_Types::Rift_Mist_Flask?tr("item.rift_mist_flask"):
           is_lingering(stack.type)?tr("item.lingering."+std::to_string(unsigned(stack.type))):
           Arrow_Ammo::tipped(stack.type)?tr("item.tipped."+std::to_string(unsigned(stack.type))):
           stack.type==k_life_charm_item?tr("item.life_charm"):
           stack.type==Web_Contact::block?tr("block.mine_cobweb"):
           stack.type==Animal_Lead::item?tr("lead.item"):
           stack.type==Block_Types::Copper_Cell?tr("block.copper_cell"):
           Detector_Rail::detector(stack.type)?tr("block.detector_rail"):
           Powered_Rail::is(stack.type)?tr("block.powered_rail"):
           stack.type==k_blank_survey_map?tr("survey.empty"):
           stack.type==k_filled_survey_map?tr("survey.title")+" #"+std::to_string(stack.survey_id):props.name) : stack.custom_name;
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
            case Block_Shape::PressurePlate:
            case Block_Shape::Button:
                slot.icon_shape=props.shape;
                break;
            case Block_Shape::Bed:
            case Block_Shape::Door:
            case Block_Shape::Trapdoor:
                break; // separate illustration stored in texture.icon
            case Block_Shape::CopperTorchPost:
                slot.icon_shape=Block_Shape::TorchPost; // neutral upright inventory pose
                break;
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
    // Read removed two-slider settings once, preserving the largest visible
    // distance selected by existing worlds. Only render_distance is saved now.
    int legacy_visual_distance = 0;
    while (std::getline(file, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        try {
            if (key == "audio_volume") m_audio.setVolume(std::stof(value));
            else if (key == "diagnostic_wal") m_diagnostic_wal_enabled = value == "1";
            else if (key == "gui_scale") m_gui_scale_setting = std::clamp(std::stoi(value), 0, 4);
            else if (key == "mouse_sensitivity") m_input_ptr->set_mouse_sensitivity(std::clamp(std::stof(value), 0.05f, 1.0f));
            else if (key == "difficulty") m_difficulty = std::clamp(std::stoi(value), 0, 2);
            else if (key == "render_distance") m_render_distance = Visual_Render_Distance::clamp(std::stoi(value));
            else if (key == "visual_render_distance")
                legacy_visual_distance = Visual_Render_Distance::clamp(std::stoi(value));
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
    if (legacy_visual_distance > 0)
        m_render_distance = std::max(m_render_distance, legacy_visual_distance);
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
    std::ostringstream out;m_minimap.write_options(out);
    save_options_with_minimap(out.str());
}

void Game::save_options_with_minimap(const std::string& options) const {
    std::ofstream file(k_options_path, std::ios::trunc);
    if (!file) return;
    file << "audio_volume=" << m_audio.volume() << "\n"
         << "diagnostic_wal=" << (m_diagnostic_wal_enabled ? 1 : 0) << "\n"
         << "gui_scale=" << m_gui_scale_setting << "\n"
         << "mouse_sensitivity=" << m_input_ptr->get_mouse_sensitivity() << "\n"
         << "difficulty=" << m_difficulty << "\n"
         << "render_distance=" << m_render_distance << "\n"
         << "flora_distance=" << m_flora_distance << "\n"
         << "vertical_distance=" << m_vertical_distance_setting << "\n"
         << "chunk_fade=" << m_chunk_fade_seconds << "\n"
         << "antialiasing=" << m_aa_mode << "\n"
         << "film_grain=" << m_film_grain << "\n"
         << "vignette=" << m_vignette_level << "\n"
         << "meshlet_renderer=" << (get_meshlet_renderer_enabled() ? 1 : 0) << "\n"
         << "gpu_backend_mode=" << m_gpu_backend_mode << "\n"
         << "language=" << Localization::get().get_language() << "\n";
    file << options;
}

int Game::get_effective_vertical_distance() const {
    if (m_vertical_distance_setting > 0) return m_vertical_distance_setting;
    return Config::auto_vertical_render_distance(get_effective_visual_distance());
}

void Game::apply_vertical_distance() {
    if (m_chunk_manager_ptr) m_chunk_manager_ptr->set_vertical_radius(get_effective_vertical_distance());
}

bool Game::supports_post_settings()const noexcept{
    return !m_window_ptr||!m_window_ptr->is_vulkan()||m_vulkan_post_capable;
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

int Game::get_effective_visual_distance() const {
    return m_render_distance;
}

int Game::get_cpu_interaction_radius() const {
    // Vulkan renders the far ring via resident GPU sources, but only nearby
    // CPU chunks participate in interaction, simulation and normal save IO.
    return Visual_Render_Distance::interactive(m_render_distance,is_vulkan_renderer());
}

void Game::apply_render_distances() {
    const int visible = get_effective_visual_distance();
    if (m_chunk_manager_ptr) {
        m_chunk_manager_ptr->set_gpu_generation_cpu_radius(get_cpu_interaction_radius());
        m_chunk_manager_ptr->set_load_radius(visible);
    }
    if (m_renderer_ptr) m_renderer_ptr->set_render_distance(visible);
    if (m_camera_ptr) m_camera_ptr->set_far_clip(Visual_Render_Distance::projection_far(visible));
    apply_vertical_distance();
}

void Game::set_render_distance(int chunks) {
    m_render_distance = Visual_Render_Distance::clamp(chunks);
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
        const auto metadata = World_Checkpoint::metadata(entry.path());
        if (metadata.empty()) continue;
        World_File file(metadata);
        World_Settings st;
        if (!file.load(st) || st.generation_algorithm != kBetaGenerationAlgorithm) continue;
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
    st.generation_algorithm = kBetaGenerationAlgorithm;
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

void Game::pump_simulation_graphics_rendezvous() {
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    // Only while the Vulkan owner exists, and before stopping its executor.
    if (m_vulkan_game_mirror) m_vulkan_graphics_world.pump();
#endif
}

bool Game::park_simulation_for_lifecycle() {
    return m_simulation_worker.park_and_drain([this]{pump_simulation_graphics_rendezvous();});
}

bool Game::stop_simulation_for_shutdown() {
    return m_simulation_worker.stop_and_drain([this]{pump_simulation_graphics_rendezvous();});
}

#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
void Game::dispatch_vulkan_lifecycle(std::function<void()> operation) {
    // A world transition already parked simulation and observed the prior
    // frame's completion. Only the owner may lend the backend. While lent,
    // GLFW runs, but the frontend cannot issue frames, commands or transitions.
    m_vulkan_graphics_world.invokeOwner([this,operation=std::move(operation)]() mutable {
        if (!m_vulkan_lifecycle_worker) {operation();return;}
        m_vulkan_lifecycle_worker->execute(std::move(operation),[this]{
            if(m_window_ptr)m_window_ptr->poll_events();
        });
    });
}
#endif

void Game::teardown_world() {
    if (!park_simulation_for_lifecycle()) throw std::runtime_error("Unsafe world teardown after simulation failure");
    m_dimension_transition.clear();
    ++m_world_identity; // previous world handles must never enter a new render frame
    m_frame_input_targets.invalidate();
    m_render_frame.invalidate();
    m_frame_view.invalidate();
    m_iso_capture_ptr.reset(); // release references before clearing the old manager
    m_diagnostic_wal.reset();
    m_gameplay_inputs.reset();
    m_simulation_commands.reset_world(); // no stale frontend commands may enter another world
    m_ui_actions.reset_session();
    m_anvil_name_input.cancel();
    m_inventory_panel_open = false;
    if (m_input_ptr) m_input_ptr->reset_tick_input();
    reset_audio_world();
    m_entity_frame.invalidate();
    m_world_frame.invalidate();
    m_prepared_chunk_exchange.invalidate();
    m_prepared_chunk_cache.clear();
    m_prepared_last_dirty=m_prepared_last_interactive=UINT64_MAX;
    m_prepared_chunk_pending=false;
    m_prepared_selected_keys.clear();
    m_prepared_selection_capacity=0;
    m_prepared_selection_epoch=m_prepared_selection_dirty=UINT64_MAX;
    m_prepared_selection_dimension=INT32_MIN;
    m_prepared_last_selection_time=m_prepared_last_capture_time={};
    m_world_resident_shared.reset();
    m_world_resident_epoch = UINT64_MAX;
    m_world_frame_last_tick = UINT64_MAX;
    m_minimap.reset();m_minimap_entities.clear();
    m_expedition.reset();
    m_advancements.reset();
    m_rail_carts.reset();
    m_row_boats.reset();
    m_armor_stands.reset();
    m_item_frames.reset();
    m_sign_edit.reset();m_sign_text.reset();
    m_crypts.reset();m_crypt_search.reset();
    close_crypt_menu();m_crypt_atlas_entry=1;
    m_minimap_gpu_tiles.reset();
    m_vulkan_feed_lifecycle.resetWorld();
    if (m_renderer_ptr) m_renderer_ptr->reset_chunk_cache();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)dispatch_vulkan_lifecycle([this]{m_vulkan_game_mirror->detachWorld();});
    if(m_chunk_manager_ptr){
        m_chunk_manager_ptr->drain_gpu_generation_stop();
        m_chunk_manager_ptr->drain_gpu_claim_publications(true);
        m_chunk_manager_ptr->drain_deferred_gpu_claim_cancels(true);
        m_chunk_manager_ptr->drain_gpu_chunk_promotion_cancels();
        m_chunk_manager_ptr->drain_gpu_promotion_requests(true);
        m_chunk_manager_ptr->drain_gpu_promotion_commits(true);
        m_chunk_manager_ptr->drain_gpu_persistence_regions(true);
        m_chunk_manager_ptr->drain_retired_gpu_chunk_releases(true);
    }
#endif
    if (m_player_ptr && m_inventory_ptr && m_camera_ptr && m_mobs.is_riding())
        apply_mob_result(m_mobs.dismount(false, mob_view(), Mob_Blocked_Fn()));
    if (m_inventory_ptr && is_container_open()) close_container();
    m_chat_open = false;
    m_chat_input.clear();
    m_chat_presentation.reset();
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
    m_fishing_line.reset();
    m_shield_guard.reset();
    m_deferred_break_effects.clear();
    m_portal_links.clear();
    m_mobs.clear();
    m_potion_clouds.clear();
    m_potion_clouds_dirty=false;
    m_pending_portal_companions = {};
    m_villages.clear();
    m_crops_ptr.reset();
    m_saplings_ptr.reset();
    if (m_chunk_manager_ptr) {
        m_chunk_manager_ptr->prepare_for_reload();
        m_chunk_manager_ptr->clear(); // save_world already committed modified chunks
        for (const glm::ivec3& position : m_chunk_manager_ptr->take_unloaded_chunk_positions()) {
            m_vulkan_feed_lifecycle.chunkUnloaded({(m_world_generator?static_cast<int32_t>(m_world_generator->get_dimension_id()):0), position.x, position.y, position.z}, m_vulkan_feed_source_generation);
        }
        m_chunk_manager_ptr.reset();
    }
    m_block_interaction_ptr.reset();
    m_world_generator.reset();
    m_dropped_items_ptr.reset();
    m_inventory_ptr.reset();
    m_player_ptr.reset();
    m_frontend_panels.publish({});
}

void Game::process_autosave() {
    using Clock=std::chrono::steady_clock;
    const auto now=Clock::now();
    if (const auto done=m_world_checkpoint.poll_background()) {
        if (*done) LOG_INFO("Autosave: checkpoint confirmed");
        else {
            LOG_ERROR("Autosave: checkpoint not confirmed; retry scheduled");
            m_autosave_due=now+std::chrono::seconds(10);
        }
    }
    // Diagnostic WAL deliberately keeps its existing synchronous checkpoint boundaries.
    if (!is_world_loaded() || m_diagnostic_wal_enabled) { m_autosave_world_identity=0; return; }
    static const auto interval=[] {
        // Test/advanced override; clamp to prevent a per-frame save loop.
        if (const char* value=std::getenv("OPTICRAFT_AUTOSAVE_SECONDS")) {
            char* end=nullptr;
            const auto n=std::strtol(value,&end,10);
            if (end!=value && *end=='\0' && n>=5 && n<=3600) return std::chrono::seconds(n);
        }
        return std::chrono::seconds(120);
    }();
    if (m_autosave_world_identity!=m_world_identity) {
        m_autosave_world_identity=m_world_identity;
        m_autosave_due=now+interval;
        return;
    }
    if (now<m_autosave_due || m_world_checkpoint.background_pending()) return;
    m_autosave_due=now+std::chrono::seconds(10);
    if (!m_is_running || m_window_ptr->should_close() || !m_application_ptr->is_playing() || m_dimension_transition.pending() ||
        m_dimension_reload_incomplete) return;
    if (!park_simulation_for_lifecycle()) return;
    const double started=glfwGetTime();
    // No panel may be closed or cursor stack moved by an automatic save.
    if (m_dimension_transition.pending() || m_dimension_reload_incomplete ||
        !m_pending_portal_companions.empty() || inventory_panel_open() || is_container_open() || m_carrier_cargo ||
        (m_inventory_ptr && m_inventory_ptr->has_carried_stack())) return;
    struct Capture_Mode {
        bool& value;
        explicit Capture_Mode(bool& v):value(v){value=true;}
        ~Capture_Mode(){value=false;}
    } mode(m_autosave_capture);
    bool accepted=false;
    try { accepted=save_world(); }
    catch (...) { LOG_ERROR("Autosave: capture threw; retry scheduled"); }
    // The capture is a lifecycle pause, not time to replay as simulation ticks.
    // The worker resumes normally in update_gameplay on the next frame.
    const double pause=std::max(0.0,glfwGetTime()-started);
    m_autosave_pause_seconds+=pause;
    if (accepted) {
        m_autosave_due=Clock::now()+interval;
        LOG_INFO("Autosave: immutable snapshot queued; gameplay may resume (capture ms="+std::to_string(pause*1000.)+")");
    } else LOG_ERROR("Autosave: capture not accepted; retry scheduled");
}

bool Game::save_world() {
    if (!park_simulation_for_lifecycle()) return false;
    validate_world_container();
    if(!recover_detached_container_cursor()){
        LOG_ERROR("Game::save_world: detached container still holds an unrecovered cursor; checkpoint cancelled");
        return false;
    }
    if (m_world_event_delivery_failed || m_tick.has_ready_events()) return false;
    if (!m_autosave_capture) m_world_checkpoint.wait_background();
    // Never publish a work tree with a half-reloaded dimension or pets in transit.
    if (m_dimension_reload_incomplete) return false;
    if (!m_pending_portal_companions.empty() &&
        (!m_chunk_manager_ptr || !m_mobs.place_portal_companions(m_pending_portal_companions,
            m_pending_companion_landing,*m_chunk_manager_ptr))) return false;
    if (!m_chunk_manager_ptr || !m_player_ptr) return true;
    if (!flush_broken_block_effects()) {
        LOG_ERROR("Game::save_world: broken block effects pending; checkpoint cancelled");return false;
    }
    if (!m_logic.flush_piston_effects()) {
        LOG_ERROR("Game::save_world: piston effects pending; checkpoint cancelled");return false;
    }
    // Close procedural admission before draining either producer. Already accepted
    // writes still drain; fresh generation keeps publishing chunks without caching.
    // RAII reopens admission on every early return and exception, after commit.
    const auto procedural_pause = m_chunk_manager_ptr->pause_procedural_writes();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    // Save runs between frames. Drain accepted GPU disk transactions BEFORE
    // the CPU flush/checkpoint, not during detach after publication.
    if(m_vulkan_game_mirror){
        bool gpu_saved=false;
        dispatch_vulkan_lifecycle([&]{gpu_saved=m_vulkan_game_mirror->flushOwnedWrites();});
        if(!gpu_saved){LOG_ERROR("Game::save_world: GPU persistence failed; world transition cancelled");return false;}
    }
#endif
    // Handle frontend-facing container changes only on the frontend. Automatic
    // saves already require an empty cursor and no open inventory/container.
    if (!m_autosave_capture) {
        if (inventory_panel_open()) on_inventory_closed();
        if (is_container_open()) close_container();
        publish_panel_state();
        if (is_container_open()) return false;
        return write_checkpoint_payload();
    }
    // Simulation is parked and the graphics backend has been handed back.
    // Lend the CPU persistence phase exclusive access to the live world. The
    // frontend only delivers platform events and retains raw input, never
    // draws, advances the world, or runs its close/transition logic here.
    auto capture=std::async(std::launch::async,[this] { return write_checkpoint_payload(); });
    while (capture.wait_for(std::chrono::milliseconds(2))!=std::future_status::ready) {
        m_window_ptr->poll_events();
    }
    return capture.get();
}

bool Game::write_checkpoint_payload() {
    if (!m_chunk_manager_ptr->save_all()) {
        LOG_ERROR("Game::save_world: chunk commit failed; world transition cancelled");
        return false;
    }

    m_world_settings.generation_folder = m_generation_folder;
    m_world_settings.game_mode = m_game_mode == Game_Mode::Survival ? "survival" : (m_spectator ? "spectator" : "creative");
    m_world_settings.last_played = now_string();
    const glm::vec3 p = m_player_ptr->get_position();
    m_world_settings.has_player_position = true;
    m_world_settings.player_x = p.x;
    m_world_settings.player_y = p.y;
    m_world_settings.player_z = p.z;
    m_world_settings.player_effects=m_player_ptr->effects().serialize();
    m_world_settings.player_absorption=m_player_ptr->absorption_snapshot();
    m_world_settings.enchant_seed=m_enchant_seed;
    m_dimension_positions[m_world_settings.dimension] = p;
    bool ok = save_dimension_positions();
    const auto snapshot = [&](const std::filesystem::path& path, auto&& write) {
        // Always try the other files as well, but never report partial success as a full save.
        ok = Atomic_File::replace(path, write) && ok;
    };
    if(m_advancements.dirty()) {
        const bool written=Atomic_File::replace(m_world_file.get_path().parent_path() / "advancements.txt",
            [&](std::ostream& out){m_advancements.write(out);});
        if(written)m_advancements.snapshot_written();
        ok=written&&ok;
    }
    if(m_expedition.dirty()) {
        const bool written=Atomic_File::replace(m_world_file.get_path().parent_path() / "expedition.txt",
            [&](std::ostream& out){m_expedition.write(out);});
        if(written)m_expedition.snapshot_written();
        ok=written&&ok;
    }
    if(m_crypts.dirty()) {
        const bool written=Atomic_File::replace(m_world_file.get_path().parent_path() / "crypts.txt",
            [&](std::ostream& out){m_crypts.write(out);});
        if(written)m_crypts.snapshot_written();
        ok=written&&ok;
    }
    if(m_survey_dirty){
        const bool written=Atomic_File::replace(m_world_file.get_path().parent_path() / "survey_maps.bin",[&](std::ostream& out){
            if(!m_survey_maps.save(out))out.setstate(std::ios::failbit);
        });
        if(written)m_survey_dirty=false;
        ok=written&&ok;
    }
    snapshot(m_world_file.get_path().parent_path() / "portal_sites.txt", [&](std::ostream& out){ m_portal_links.save(out); });
    if(m_sign_text.dirty()){
        const bool written=Atomic_File::replace(dimension_data_file("sign_text"),[&](std::ostream& out){m_sign_text.write(out);});
        if(written)m_sign_text.clean();
        ok=written&&ok;
    }
    if(m_item_frames.dirty()){
        const bool written=Atomic_File::replace(dimension_data_file("item_frames"),
            [&](std::ostream& out){m_item_frames.write(out);});
        if(written)m_item_frames.clean();
        ok=written&&ok;
    }
    if(m_armor_stands.dirty()){
        const bool written=Atomic_File::replace(dimension_data_file("armor_stands"),
            [&](std::ostream& out){m_armor_stands.write(out);});
        if(written)m_armor_stands.clean();
        ok=written&&ok;
    }
    if(m_row_boats.dirty()){
        const bool written=Atomic_File::replace(dimension_data_file("row_boats"),
            [&](std::ostream& out){m_row_boats.write(out);});
        if(written)m_row_boats.clean();
        ok=written&&ok;
    }
    if(m_rail_carts.dirty()){
        const bool written=Atomic_File::replace(dimension_data_file("rail_carts"),
            [&](std::ostream& out){m_rail_carts.write(out);});
        if(written)m_rail_carts.clean();
        ok=written&&ok;
    }
    if(m_dropped_items_ptr) snapshot(dimension_data_file("dropped_items"), [&](std::ostream& out){m_dropped_items_ptr->save(out);});
    snapshot(dimension_data_file("fires"), [&](std::ostream& out){ m_fire.save(out); });
    if(m_potion_clouds_dirty){
        const bool written=Atomic_File::replace(dimension_data_file("potion_clouds"),
            [&](std::ostream& out){Lingering_Potion::save(out,m_potion_clouds);});
        if(written)m_potion_clouds_dirty=false;
        ok=written&&ok;
    }
    if(m_tnt.needs_snapshot()){
        const bool written=Atomic_File::replace(dimension_data_file("tnt_fuses"),
            [&](std::ostream& out){m_tnt.save(out,m_tick.current_tick());});
        if(written)m_tnt.snapshot_written();
        ok=written&&ok;
    }
    if (!m_day_night_cycle.is_frozen()) {
        m_world_settings.day_time = m_day_night_cycle.get_normalized_time();
        m_world_settings.day_count = m_day_night_cycle.get_day_count();
    }
    if (!m_autosave_capture && m_carrier_cargo) close_container();
    snapshot(dimension_data_file("pets"), [&](std::ostream& out){ m_mobs.save_pets(out); });
    snapshot(dimension_data_file("bosses"), [&](std::ostream& out){ m_mobs.save_bosses(out); });
    snapshot(dimension_data_file("wild_mobs"), [&](std::ostream& out){ m_mobs.save_wild(out); });
    snapshot(dimension_data_file("carriers"), [&](std::ostream& out){ m_mobs.save_carriers(out); });
    if (m_world_settings.dimension == "overworld") {
        snapshot(dimension_data_file("villagers"), [&](std::ostream& out){ out << m_villages.serialize(); });
    }
    snapshot(dimension_data_file("deferred_breaks"), [&](std::ostream& out){ m_deferred_break_effects.save(out); });
    snapshot(dimension_data_file("copper_logic"), [&](std::ostream& out){ m_logic.save(out); });
    if (m_inventory_ptr) {
        m_inventory_ptr->drop_carried_into_inventory();
        snapshot(m_world_file.get_path().parent_path() / "inventory.txt", [&](std::ostream& out){ out << m_inventory_ptr->serialize(); });
    }
    if (m_crops_ptr) snapshot(dimension_data_file("crops"), [&](std::ostream& out){ out << m_crops_ptr->serialize(); });
    if (m_saplings_ptr) snapshot(dimension_data_file("saplings"), [&](std::ostream& out){ out << m_saplings_ptr->serialize(); });
    // All gameplay writers target the working tree; only a complete snapshot is published.
    if (!ok || !m_world_file.save(m_world_settings)) return false;
    m_minimap.flush_tiles(true);
    m_diagnostic_wal.reset(); // publication may be uncertain even when commit returns false
    if (!m_world_file.checkpoint([&]{
        return m_autosave_capture ? m_world_checkpoint.start_background() : m_world_checkpoint.commit();
    })) {
        LOG_ERROR("Game::save_world: world checkpoint not confirmed");
        return false;
    }
    return true;
}

bool Game::service_world_event_barrier() {
    // Called only after parking the simulation and reclaiming the backend.
    if (m_world_event_delivery_failed) return false;
    try { return m_tick.service_ready_events(); }
    catch (...) {
        m_world_event_delivery_failed=true;
        request_exit();
        LOG_ERROR("Tick event delivery failed at a world boundary; retaining the last checkpoint");
        return false;
    }
}

bool Game::close_world_pending_events() const {
    // The caller just attempted close_world(), so the owner has handed back
    // world state before the frontend can read the bus.
    return !m_world_event_delivery_failed && !m_simulation_worker.has_failed() &&
        m_simulation_worker.quiescent() && m_tick.has_ready_events();
}

bool Game::close_world() {
    if (!park_simulation_for_lifecycle()) return false;
    if (!is_world_loaded()) return true;
    if (!service_world_event_barrier()) return false;
    LOG_INFO("Close world: saving checkpoint");
    if (!save_world()) return false;
    LOG_INFO("Close world: checkpoint confirmed, retiring world resources");
    m_render_frame.invalidate();
    m_frame_view.invalidate();
    teardown_world();
    Region_File::forget_under(m_world_checkpoint.working());
    m_world_checkpoint.retire_work();
    m_world_checkpoint.close();
    m_world_dir.clear();
    return true;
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

bool Game::load_world(const std::string& dir, std::optional<Checkpoint_Integrity::Digest> expected) {
    OC_ZONE("Game::load_world");
    const auto root = fs::path(k_worlds_root) / dir;
    // Reject incompatible data before locking/recovering the world or closing
    // the current session. The beta never rewrites an older world's files.
    const auto metadata = World_Checkpoint::metadata(root);
    World_Settings preview;
    if (!metadata.empty() && World_File(metadata).load(preview) &&
        preview.generation_algorithm != kBetaGenerationAlgorithm) {
        LOG_ERROR("Unsupported world generation version; create a new world: " + dir);
        return false;
    }
    if (!park_simulation_for_lifecycle()) return false;
    if (is_world_loaded() && !close_world()) return false;

    Region_File::forget_under(root / ".world_tx" / "work");
    if (!m_world_checkpoint.open(root)) {
        LOG_ERROR("Cannot recover or lock world: " + dir);
        return false;
    }
    if(expected && m_world_checkpoint.diagnostic_base()!=expected) {
        m_world_checkpoint.close();
        LOG_ERROR("Dimension recovery: checkpoint identity mismatch");
        return false;
    }
    World_File file(m_world_checkpoint.working() / "world.json");
    World_Settings st;
    if (!file.load(st)) {
        LOG_ERROR("Cannot load world: " + dir);
        m_world_checkpoint.close();
        return false;
    }
    if (st.generation_algorithm != kBetaGenerationAlgorithm) {
        LOG_ERROR("Unsupported world generation version; create a new world: " + dir);
        m_world_checkpoint.close();
        return false;
    }
    if (!find_dimension_info(st.dimension)) {
        LOG_ERROR("Missing dimension definition: " + st.dimension);
        m_world_checkpoint.close();
        return false;
    }
    if (!file.prepare_dimension_regions()) {
        LOG_ERROR("Cannot prepare dimension region files: " + dir);
        Region_File::forget_under(m_world_checkpoint.working());
        m_world_checkpoint.close();
        return false;
    }
    m_diagnostic_wal.reset();
    m_world_dir = dir;
    m_world_file = file;
    m_world_settings = st;
    load_dimension_positions();
    m_generation_folder = st.generation_folder;
    m_game_mode = st.game_mode == "survival" ? Game_Mode::Survival : Game_Mode::Creative;
    m_spectator = st.game_mode == "spectator";

    // Load pets before constructing the streaming world. If valid records
    // cannot be instantiated, do not open or later overwrite this snapshot.
    Tnt_Queue loaded_fuses;
    std::vector<Lingering_Potion::Cloud> loaded_clouds;
    if(!load_dimension_drops(st.dimension,m_dropped_items_ptr)||!load_dimension_pets()||
       !load_dimension_deferred_breaks(st.dimension,m_deferred_break_effects)||
       !load_dimension_fuses(st.dimension,loaded_fuses)||
       !load_dimension_potion_clouds(st.dimension,loaded_clouds)) {
        LOG_ERROR("Cannot load world pets, physical items, deferred effects, fuses or potion clouds: " + dir);
        m_dropped_items_ptr.reset();
        m_deferred_break_effects.clear();
        m_mobs.clear();
        m_potion_clouds.clear();
        m_potion_clouds_dirty=false;
        Region_File::forget_under(m_world_checkpoint.working());
        m_world_checkpoint.close();
        m_world_dir.clear();
        return false;
    }
    if(!m_advancements.open(m_world_file.get_path().parent_path() / "advancements.txt"))
        LOG_ERROR("Advancements ledger is invalid; keeping the previous file unchanged.");
    if(!m_expedition.open(m_world_file.get_path().parent_path() / "expedition.txt"))
        LOG_ERROR("Expedition journal is invalid; keeping the previous file unchanged.");
    if(!m_crypts.open(m_world_file.get_path().parent_path() / "crypts.txt"))
        LOG_ERROR("Crypt ledger is invalid; keeping the previous file unchanged.");
    m_survey_maps.clear();m_survey_open=0;m_survey_dirty=false;m_survey_available=true;
    {
        const auto path=m_world_file.get_path().parent_path()/"survey_maps.bin";
        std::error_code ec;
        if(std::filesystem::exists(path,ec)){
            std::ifstream survey(path,std::ios::binary);
            try {m_survey_available=survey&&m_survey_maps.open(survey);}
            catch(const std::bad_alloc&){m_survey_available=false;}
        }else if(ec)m_survey_available=false;
        if(!m_survey_available)LOG_ERROR("Survey maps invalid; leaving original file unchanged");
    }
    glm::vec3 saved(st.player_x, st.player_y, st.player_z);
    setup_world_objects(st.has_player_position ? &saved : nullptr);
    m_tnt=std::move(loaded_fuses);
    m_potion_clouds=std::move(loaded_clouds);
    m_potion_clouds_dirty=false;
    m_loading_world = true;
    // A load may occur in the middle of a frontend frame. Do not apply the
    // previous world's frame delta to the new scheduler, or count load time.
    m_sim_frame_delta=0.;
    m_last_frame_time=glfwGetTime();
    LOG_INFO("Loaded world \"" + st.name + "\" from " + file.get_path().string());
    return true;
}

void Game::setup_world_objects(const glm::vec3* saved_position) {
    m_chunk_manager_ptr = std::make_unique<Chunk_Manager>(m_render_distance, m_simulation_backend_policy.allow_legacy_gpu_worldgen(),
        m_simulation_backend_policy.graphics_owned_legacy_worldgen());
    m_chunk_manager_ptr->set_block_change_listener([this](glm::ivec3 p,auto previous){block_change_tick_notice(p,previous);});
    m_chunk_manager_ptr->set_gpu_generation_cpu_radius(get_cpu_interaction_radius());
    m_chunk_manager_ptr->set_vulkan_primary(m_window_ptr->is_vulkan());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_chunk_manager_ptr->set_vulkan_worldgen(&m_vulkan_game_mirror->worldgenRuntime());
#endif
    apply_vertical_distance();
    {
        auto generator = std::make_shared<World_Generator>(m_generation_folder, m_world_settings.seed,
                                                         dimension_from_name(m_world_settings.dimension));
        generator->set_biome(biome_from_name(m_world_settings.biome));
        generator->set_generation_algorithm(m_world_settings.generation_algorithm);
        m_world_generator = std::move(generator);
    }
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
    m_player_ptr->restore_absorption(m_world_settings.player_absorption);
    if(!m_world_settings.player_effects.empty()&&!m_player_ptr->effects().deserialize(m_world_settings.player_effects)) LOG_ERROR("Invalid player effect snapshot");
    m_inventory_ptr = std::make_unique<Inventory>();
    m_player_ptr->set_lethal_damage_rescue([](void* owner) noexcept {
        auto& game=*static_cast<Game*>(owner);
        if(game.m_game_mode!=Game_Mode::Survival||game.m_spectator||!game.m_inventory_ptr||
           !game.m_inventory_ptr->consume_held(k_life_charm_item))return false;
        try {
            game.m_audio.play(Audio::Sound::Crystal,{},.85f,4,true);
            game.push_chat_message(tr("life_charm.saved"));
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Life Charm] Lethal damage intercepted");
        }catch(...) {}
        return true;
    },this);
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
    m_rain_cauldron_index.clear();
    m_covered_paths.clear();
    {std::ifstream logic(dimension_data_file("copper_logic"));
        if(logic&&!m_logic.load(logic))LOG_ERROR("Invalid Copper Logic snapshot; rebuilding from loaded blocks");}
    m_copper_visual_tick.reset();
    m_copper_visual_generation = 0;
    m_copper_wire_visual.clear();
    m_logic_scan_timer = 0;
    // Физические предметы загружены до начала построения мира.
    m_container_session = Container_Session{};
    m_open_container_paired = nullptr;
    m_open_world_container=false;
    m_open_container_peer_pos.reset();
    m_enchant_seed = m_world_settings.enchant_seed;
    m_chat_presentation.clear_log();
    m_mobs.reset_timers();
    load_villagers();
    {std::ifstream wild(dimension_data_file("wild_mobs"));if(wild)m_mobs.load_wild(wild);}
    {std::ifstream bosses(dimension_data_file("bosses"));if(bosses)m_mobs.load_bosses(bosses);}
    {std::ifstream carriers(dimension_data_file("carriers"));if(carriers)m_mobs.load_carriers(carriers);}
    load_rail_carts();
    load_row_boats();
    load_armor_stands();
    load_item_frames();
    load_sign_text();
    m_tick.reset();
    m_simulation_tps.invalidate();
    m_player_next_attack_tick = m_next_projectile_tick = 0;
    m_bow_charge=m_drink_progress=0.f;m_use_slot=-1;m_use_item=Block_Types::Air;
    (void)m_input_ptr->latch_tick_input(false);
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

    m_camera_ptr = std::make_unique<Camera>(
        start + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -30.0f);
    reset_player_interpolation();

    m_chunk_manager_ptr->set_world_generator(m_world_generator);
    m_chunk_manager_ptr->set_texture_atlas(m_renderer_ptr->get_texture_atlas());
    m_chunk_manager_ptr->set_world_storage(m_world_file, m_world_generator->get_storage_key());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_vulkan_graphics_world.invokeOwner([this]{
        m_vulkan_game_mirror->attachWorld(*m_chunk_manager_ptr);
        const auto capacity=m_vulkan_game_mirror->cpuMirrorCapacity();
        m_vulkan_chunk_feed.setTrackedBudget(capacity);
        m_prepared_capacity.store(capacity,std::memory_order_release);
    });
    // New Chunk_Manager can now emit events with this exact generation. Older
    // producers must not adopt this token after a world reset.
    m_vulkan_feed_source_generation=m_vulkan_feed_lifecycle.generation();
#endif
    apply_render_distances();
    m_chunk_manager_ptr->update_player_position(start.x, start.y, start.z);
}

bool Game::debug_command_world_ready() const {
    if (m_simulation_worker.quiescent()) return get_world_load_progress() >= 1.0f;
    const auto frame=m_frame_view.acquire();
    return frame && frame->command_world_ready;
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
    const auto cursor = m_window_ptr->cursor_position();
    return {static_cast<float>(cursor.x), static_cast<float>(cursor.y)};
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
    m_renderer_ptr->drain_chunk_cache();
    m_renderer_ptr->clear_screen(Config::clear_color_r, Config::clear_color_g, Config::clear_color_b);
}

bool Game::has_presented_pause_screen() const {
    const auto& targets=m_frame_input_targets.shown();
    return targets.pause_menu && targets.pause_width==m_window_ptr->get_width() &&
        targets.pause_height==m_window_ptr->get_height();
}

void Game::render_pause_screen(const Hud_Screen& screen,int hovered) {
    render_hud_screen(screen,hovered);
    auto& targets=m_frame_input_targets.draft();
    targets.pause_menu=true;
    targets.pause_width=m_window_ptr->get_width();
    targets.pause_height=m_window_ptr->get_height();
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

void Game::begin_text_input(std::string* target, size_t max_length) {
    m_text_target = target;
    m_text_max = max_length;
    m_text_backspace_timer = 0.0f;
}

void Game::end_text_input() { m_text_target = nullptr; }

void Game::update_text_input(float delta_time) {
    if (m_chat_open) return;
    if (!m_text_target) {
        if (!m_frame_input_targets.shown().panel.anvil_editing) return;
        using K=Simulation_Ui_Action_Inbox::Kind;
        if (m_input_ptr->is_key_pressed(GLFW_KEY_BACKSPACE)) {
            post_anvil_text(K::Anvil_Backspace);m_anvil_backspace_timer=.4f;
        } else if (m_input_ptr->is_key_held(GLFW_KEY_BACKSPACE)) {
            m_anvil_backspace_timer-=delta_time;
            if (m_anvil_backspace_timer<=0.f) {
                post_anvil_text(K::Anvil_Backspace);m_anvil_backspace_timer=.04f;
            }
        }
        return;
    }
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
    if(m_frame_input_targets.shown().panel.kind==Game_Panel_Frame::Kind::Sign){
        post_sign_input(Simulation_Ui_Action_Inbox::Kind::Sign_Character,codepoint);
        return;
    }
    if (m_chat_open) {
        if (Utf8::length(m_chat_input) < k_chat_input_max) {
            Utf8::append(m_chat_input, codepoint);
            m_chat_history_index = -1;
        }
    } else if (m_text_target) {
        if(Utf8::length(*m_text_target) < m_text_max) Utf8::append(*m_text_target, codepoint);
    } else if (const auto& shown=m_frame_input_targets.shown();shown.expedition&&shown.expedition->recipes) {
        Simulation_Ui_Action_Inbox::Action action;
        action.kind=Simulation_Ui_Action_Inbox::Kind::Recipe_Character;action.codepoint=codepoint;
        if(m_ui_actions.post({shown.expedition_generation},action)==Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)
            LOG_WARN("Recipe search character queue full");
    } else if (m_frame_input_targets.shown().panel.anvil_can_edit || m_frame_input_targets.shown().panel.anvil_editing) {
        post_anvil_text(Simulation_Ui_Action_Inbox::Kind::Anvil_Character,codepoint);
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
        } else if (slot.id==k_inventory_offhand) {
            v.slots.push_back(make_hud_slot(m_inventory_ptr->offhand()));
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

void Game::draw_inventory_overlay(const Game_Frame_View& frame) {
    if(!frame.ui || !frame.ui->panel) return;
    const auto& v=*frame.ui->panel;
    if(v.kind!=Game_Panel_Frame::Kind::Inventory) return;
    const glm::vec2 cursor=get_cursor_position();
    const int w=m_window_ptr->get_width(),h=m_window_ptr->get_height();
    const int hovered=Hud::get_panel_slot_at(w,h,v.layout,cursor.x,cursor.y);
    m_hud_ptr->draw_panel_screen(w,h,m_renderer_ptr->get_texture_atlas(),v.layout,v.slots,hovered,
        v.carried?&*v.carried:nullptr,cursor.x,cursor.y,v.title);
    if(v.layout.player_preview && v.layout.preview_model) draw_inventory_model_preview(v.layout,frame);
    m_frame_input_targets.draft().panel.presented(v,w,h);
}

// Модель игрока в окне инвентаря: своя камера, поворот покачивается. Рисуется поверх плоской рамки.
void Game::draw_inventory_model_preview(const Hud_Panel_Layout& layout,const Game_Frame_View& frame) {
    if(!frame.player_model || !frame.player_model->preview.model) return;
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
    Player_Model::render_preview(*frame.player_model,*mob_shader,view,projection,frame.environment.ambient,yaw);
    m_renderer_ptr->end_sub_viewport(w, h);
}

void Game::post_ui_action(Simulation_Ui_Action_Inbox::Kind kind, bool right, int page) {
    Simulation_Ui_Action_Inbox::Action action;
    action.kind = kind;
    action.right = right;
    action.page_direction = page;
    const auto cursor = get_cursor_position();
    action.cursor_x = cursor.x;
    action.cursor_y = cursor.y;
    action.width = m_window_ptr->get_width();
    action.height = m_window_ptr->get_height();
    action.left_held = m_input_ptr->is_mouse_button_held(GLFW_MOUSE_BUTTON_LEFT);
    action.shift = m_input_ptr->is_key_held(GLFW_KEY_LEFT_SHIFT) ||
                   m_input_ptr->is_key_held(GLFW_KEY_RIGHT_SHIFT);
    const auto ticket=m_ui_actions.ticket();
    if(!m_frame_input_targets.shown().panel.accepts(kind!=Simulation_Ui_Action_Inbox::Kind::Container_Click,
        ticket.generation,action.width,action.height)) return;
    if (kind==Simulation_Ui_Action_Inbox::Kind::Container_Click && m_frame_input_targets.shown().enchant_tier>0 &&
        ticket.generation==m_frame_input_targets.shown().enchant_generation &&
        action.width==m_frame_input_targets.shown().enchant_width && action.height==m_frame_input_targets.shown().enchant_height) {
        // Геометрия кнопок не зависит от содержимого; используем последний снимок.
        Hud_Panel_Layout layout; layout.enchant_choices=true; layout.size=m_frame_input_targets.shown().enchant_size;
        const int index=Hud::get_panel_enchant_button_at(action.width,action.height,layout,action.cursor_x,action.cursor_y);
        if (index>=0 && index<3) {
            const auto& o=m_frame_input_targets.shown().enchant_offers[static_cast<size_t>(index)];
            action.enchant_seed=m_frame_input_targets.shown().enchant_seed; action.enchant_index=index;
            action.enchant_tier=m_frame_input_targets.shown().enchant_tier; action.enchant_kind=static_cast<int>(o.kind);
            action.enchant_level=o.level; action.enchant_required_level=o.required_level;
            action.enchant_xp_cost=o.xp_cost; action.enchant_lapis_cost=o.lapis_cost;
            action.enchant_available=o.available;
        }
    }
    if (kind==Simulation_Ui_Action_Inbox::Kind::Container_Click &&
        ticket.generation==m_frame_input_targets.shown().anvil_generation && action.width==m_frame_input_targets.shown().anvil_width &&
        action.height==m_frame_input_targets.shown().anvil_height) action.anvil_display_token=m_frame_input_targets.shown().anvil_token;
    const auto result = m_ui_actions.post(ticket, action);
    if (result == Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)
        LOG_WARN("UI action queue full: input not applied");
}

bool Game::request_panel_action(Simulation_Ui_Action_Inbox::Kind kind) {
    using K=Simulation_Ui_Action_Inbox::Kind;
    if(kind!=K::Inventory_Open&&kind!=K::Inventory_Close&&kind!=K::Container_Close&&kind!=K::Expedition_Open)return false;
    const auto ticket=m_ui_actions.ticket();
    if(kind==K::Container_Close && (!m_frame_input_targets.shown().panel.kind ||
        *m_frame_input_targets.shown().panel.kind==Game_Panel_Frame::Kind::Inventory || m_frame_input_targets.shown().panel.generation!=ticket.generation))return false;
    Simulation_Ui_Action_Inbox::Action action;action.kind=kind;
    const auto result=m_ui_actions.post(ticket,action);
    if(result==Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)LOG_WARN("Panel lifecycle queue full");
    // Opening inventory cancels already captured gameplay actions, as before
    // the move to the UI queue. No mutation of live inventory here.
    if((kind==K::Inventory_Open||kind==K::Expedition_Open)&&result==Simulation_Ui_Action_Inbox::Post_Result::Accepted)m_gameplay_inputs.reset();
    return result==Simulation_Ui_Action_Inbox::Post_Result::Accepted;
}

void Game::apply_panel_frontend_effect(){
    auto effect=m_ui_actions.take_effect();if(!effect)return;
    if(effect->save_options)save_options_with_minimap(effect->minimap_options);
    if(effect->chat_draft){open_chat(true);m_chat_input=std::move(*effect->chat_draft);m_chat_presentation.update_frontend(0.f,true,m_chat_input);}
    // Cursor state follows the acknowledged panel state in Application.
}

void Game::process_ui_actions(int width,int height) {
    for (std::size_t n = 0; n < Simulation_Ui_Action_Inbox::k_frame_budget; ++n) {
        const auto next = m_ui_actions.take_one();
        if (!next) break;
        const auto& action = *next;
        if (!m_ui_actions.current(action.generation)) break; // panel/world changed during dispatch
        if (Simulation_Ui_Action_Inbox::is_anvil_text(action.kind)) {
            apply_anvil_text(action);
            continue; // text commands have no pixel coordinates
        }
        using K=Simulation_Ui_Action_Inbox::Kind;
        if(action.kind>=K::Sign_Character&&action.kind<=K::Sign_Cancel){
            apply_sign_input(action);continue;
        }
        if(action.kind==K::Inventory_Open){if(!m_inventory_panel_open&&!is_container_open()&&!minimap_panel_open()&&!m_crypt_menu)on_inventory_opened();continue;}
        if(action.kind==K::Expedition_Open){
            if(!m_crypt_menu&&!m_inventory_panel_open&&!is_container_open()&&!minimap_panel_open()){
                m_crypt_menu=true;m_crypt_atlas=false;m_crypt_confirm=false;
                m_crypt_menu_feedback.clear();m_crypt_menu_error=false;m_ui_actions.reset_session();
            }
            continue;
        }
        if(action.kind==K::Recipe_Character||action.kind==K::Recipe_Backspace){
            if(m_crypt_menu&&m_notebook_tab==Notebook_Tab::Recipes)edit_recipe_search(action);
            continue;
        }
        if(action.kind==K::Expedition_Action){
            if(m_crypt_menu&&(action.expedition==Crypt_Menu::Action::Close||(action.width==width&&action.height==height)))
                apply_crypt_menu(action);
            continue;
        }
        if(action.kind==K::Inventory_Close){if(m_inventory_panel_open)on_inventory_closed();continue;}
        if(action.kind==K::Container_Close){if(is_container_open())close_container();continue;}
        if(action.kind==K::Minimap_Panel){
            if(action.minimap.pressed(Minimap_Panel_Input::Close)||(action.width==width&&action.height==height))apply_minimap_panel(action);
            continue;
        }
        // A resize can invalidate pixel-to-slot mapping; never hit a different slot.
        if (action.width != width || action.height != height) continue;
        switch (action.kind) {
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Click:
            if (m_inventory_panel_open && !is_container_open()) apply_inventory_click(action);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Release:
            if (m_inventory_panel_open && !is_container_open()) apply_inventory_release(action);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Inventory_Page:
            if (m_inventory_panel_open && !is_container_open()) apply_inventory_page(action.page_direction);
            break;
        case Simulation_Ui_Action_Inbox::Kind::Container_Click:
            if (!m_inventory_panel_open && is_container_open() && !m_anvil_name_input.editing(action.generation)) apply_container_click(action);
            break;
        default: break; // text handled above
        }
    }
    publish_panel_state();
}

void Game::inventory_click(bool right) {
    post_ui_action(Simulation_Ui_Action_Inbox::Kind::Inventory_Click, right);
}

void Game::apply_inventory_click(const Simulation_Ui_Action_Inbox::Action& action) {
    const bool right = action.right;
    m_inventory_drag_origin=-1;
    const Panel_View v = build_inventory_panel();
    const glm::vec2 cursor{action.cursor_x, action.cursor_y};
    const int w = action.width, h = action.height;

    const int category = Hud::get_panel_category_button_at(w, h, v.layout, cursor.x, cursor.y);
    if (category >= 0) {
        m_audio.play(Audio::Sound::Switch,glm::vec3(0),.35f,1,true);
        m_inventory_ptr->set_creative_category(static_cast<size_t>(category));
        return;
    }
    const int page_button = Hud::get_panel_page_button_at(w, h, v.layout, cursor.x, cursor.y);
    if (page_button >= 0) {
        m_audio.play(Audio::Sound::Switch,glm::vec3(0),.35f,1,true);
        apply_inventory_page(page_button == 0 ? -1 : 1);
        return;
    }
    const int index = Hud::get_panel_slot_at(w, h, v.layout, cursor.x, cursor.y);
    if (index < 0) return;
    const int id = v.layout.slots[static_cast<size_t>(index)].id;

    const auto mutate=[&](auto&& edit){
        Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,edit);
    };
    using namespace Panel_Layouts::Panel_Slot_Ids;
    if(id==k_inventory_craft_output){
        auto ingredients=[&](){int n=0;for(size_t i=0;i<Inventory::k_craft_size;++i)n+=m_inventory_ptr->get_craft_slot(i).count;return n;};
        int before=ingredients();bool shift=!right && action.shift;
        mutate([&](Inventory& i){if(shift)i.quick_craft_output();else i.click_craft_output();});
        if(ingredients()<before){
            award_advancement(Advancements::Id::Craft);
            m_audio.play(Audio::Sound::Craft,glm::vec3(0),.65f,2,true);
        }
        return;
    }
    m_audio.play(Audio::Sound::Click,glm::vec3(0),.35f,1,true);
    auto is_craft_grid_id = [](int slot_id) {
        return slot_id >= k_inventory_craft_base && slot_id < k_inventory_craft_base + k_inventory_craft_count;
    };
    const bool shift = !right && action.shift;
    if(id==k_creative_trash){bool discarded=false;mutate([&](Inventory& i){discarded=i.discard_carried_creative();});if(discarded)m_audio.play(Audio::Sound::Trash,{},.6f,2,true);return;}
    if (id >= k_creative_palette_base && id < k_creative_palette_base + k_creative_palette_count) {
        bool discarded=false;
        mutate([&](Inventory& i){discarded=i.discard_carried_creative();if(!discarded)i.click_palette_slot(static_cast<size_t>(id-k_creative_palette_base),right);});
        if(discarded){m_audio.play(Audio::Sound::Trash,{},.6f,2,true);return;}
        if(!right&&m_inventory_ptr->has_carried_stack())m_inventory_drag_origin=id;
        return;
    }
    if(id==k_inventory_offhand){
        mutate([&](Inventory& i){i.click_offhand(right);});
        m_shield_guard.reset();
        return;
    }
    if (shift) {
        if (id >= 0 && id < static_cast<int>(Inventory::k_panel_slot_count)) mutate([&](Inventory& i){i.quick_move_panel(static_cast<size_t>(id));});
        else if (is_craft_grid_id(id)) mutate([&](Inventory& i){i.quick_move_craft_slot(static_cast<size_t>(id-k_inventory_craft_base));});
        else if (id == k_inventory_craft_output) mutate([](Inventory& i){i.quick_craft_output();});
        return;
    }

    if (id >= 0 && id < static_cast<int>(Inventory::k_panel_slot_count)) {
        const bool pickup=!right&&!m_inventory_ptr->has_carried_stack();
        mutate([&](Inventory& i){if(right)i.right_click_panel_slot(static_cast<size_t>(id));else i.click_panel_slot(static_cast<size_t>(id));});
        if(pickup&&m_inventory_ptr->has_carried_stack()&&m_game_mode==Game_Mode::Creative)m_inventory_drag_origin=id;
    } else if (is_craft_grid_id(id)) {
        mutate([&](Inventory& i){i.click_craft_slot(static_cast<size_t>(id-k_inventory_craft_base),right);});
    } else if (id == k_inventory_craft_output) {
        mutate([](Inventory& i){i.click_craft_output();});
    } else if (id >= k_inventory_armor_base && id < k_inventory_armor_base + k_inventory_armor_count) {
        const auto idx=static_cast<size_t>(id-k_inventory_armor_base);
        const auto before=m_inventory_ptr->get_armor_slot(idx);
        mutate([&](Inventory& i){i.click_armor_slot(idx,right);});
        const auto after=m_inventory_ptr->get_armor_slot(idx);
        if(before.type!=after.type||before.count!=after.count)m_audio.play(Audio::Sound::Equip,{},.55f,2,true);
    }
}

void Game::inventory_release() {
    if (m_frame_input_targets.shown().panel.inventory_dragging && !m_input_ptr->is_mouse_button_held(GLFW_MOUSE_BUTTON_LEFT))
        post_ui_action(Simulation_Ui_Action_Inbox::Kind::Inventory_Release);
}

void Game::apply_inventory_release(const Simulation_Ui_Action_Inbox::Action& action) {
    if(m_inventory_drag_origin<0||action.left_held)return;
    const int origin=m_inventory_drag_origin;m_inventory_drag_origin=-1;
    if(!m_inventory_ptr->has_carried_stack())return;
    const auto v=build_inventory_panel();
    const int index=Hud::get_panel_slot_at(action.width,action.height,v.layout,action.cursor_x,action.cursor_y);
    if(index>=0&&v.layout.slots[size_t(index)].id!=origin) {
        auto click = action;
        click.kind = Simulation_Ui_Action_Inbox::Kind::Inventory_Click;
        click.right = false;
        click.shift = false;
        apply_inventory_click(click);
    }
    m_inventory_drag_origin=-1;
}

void Game::inventory_change_page(int direction) {
    post_ui_action(Simulation_Ui_Action_Inbox::Kind::Inventory_Page, false, direction);
}

void Game::apply_inventory_page(int direction) {
    if (direction > 0) m_inventory_ptr->next_page();
    else m_inventory_ptr->previous_page();
}

void Game::on_inventory_opened(){
    m_ui_actions.reset_session();
    m_inventory_ptr->reveal_container_return();
    m_audio.play(Audio::Sound::InventoryOpen,{},.55f,2,true);
    m_inventory_panel_open.store(true,std::memory_order_release);}
void Game::on_inventory_closed() {
    m_ui_actions.reset_session();
    m_inventory_drag_origin=-1;
    m_audio.play(Audio::Sound::InventoryClose,{},.55f,2,true);
    // Если панель закрыли, держа стак на курсоре (или оставив предметы в сетке крафта),
    // всё раскладывается обратно по инвентарю, а не исчезает.
    m_inventory_ptr->drop_carried_into_inventory();
    m_inventory_panel_open.store(false,std::memory_order_release);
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
        v.title = m_container_session.get_type()==Block_Entity_Type::Hopper?(m_freight_cargo?tr("panel.hopper_cart"):"Hopper"):m_container_session.get_type()==Block_Entity_Type::Copper_Dispenser?"Copper Dispenser":"Copper Dropper";
        v.layout = Panel_Layouts::chest(own, true, offset, k_hotbar_start);
        break;
    case Block_Entity_Type::Rift_Coffer:
        v.title="Rift Coffer";
        v.layout=Panel_Layouts::chest(own,true,offset,k_hotbar_start);
        break;
    case Block_Entity_Type::Signal_Chest:
        v.title=tr(paired?"panel.large_signal_chest":"panel.signal_chest");
        v.layout=Panel_Layouts::chest(content_count,true,offset,k_hotbar_start);
        break;
    case Block_Entity_Type::Chest:
        v.title = m_freight_cargo ? tr("panel.freight_cart") : m_carrier_cargo ? "Slime Jellyfish cargo ("+std::to_string(own/27)+"/3)" : tr(paired > 0 ? "panel.large_chest" : "panel.chest");
        v.layout = Panel_Layouts::chest(content_count, true, offset, k_hotbar_start);
        break;
    case Block_Entity_Type::Copper_Assembler:
        v.title = tr("block.copper_assembler");
        v.layout = Panel_Layouts::crafting_table(own,true,offset,k_hotbar_start,false);
        for(auto& slot:v.layout.slots)
            if(slot.id>=0&&slot.id<static_cast<int>(own))
                slot.disabled=m_container_session.assembler_disabled(static_cast<size_t>(slot.id));
        v.layout.labels.push_back({tr("panel.assembler_toggle"),{94.f,33.f}});
        break;
    case Block_Entity_Type::Crafting_Table:
        v.title = tr("panel.crafting");
        v.layout = Panel_Layouts::crafting_table(own, true, offset, k_hotbar_start);
        break;
    case Block_Entity_Type::Anvil: {
        v.title="Anvil";
        v.layout=Panel_Layouts::anvil(offset,k_hotbar_start);
        v.anvil_offer=m_container_session.anvil_offer();
        const auto& o=v.anvil_offer;
        v.layout.labels.push_back({o.result.is_empty()?"No result":("XP: "+std::to_string(o.cost)+" / Donor: "+std::to_string(o.donor_count)),{8.f,58.f}});
        const auto item=m_container_session.get_container_slot(0);
        if(m_anvil_name_input.editing(m_ui_actions.ticket().generation))v.layout.labels.push_back({"Name: "+m_anvil_name_input.draft()+"_",{8.f,65.f}});
        else if(!item.is_empty())v.layout.labels.push_back({"R: "+m_container_session.anvil_name().value_or(item.custom_name.empty()?get_block_props(item.type).name:item.custom_name),{8.f,65.f}});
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
        v.enchant_offers=Enchanting::offers(input,tier,m_enchant_seed);
        const auto& options=v.enchant_offers;
        for (int i=0;i<3;++i) {
            const auto& option=options[static_cast<size_t>(i)];
            v.layout.enchant_enabled[static_cast<size_t>(i)] = Enchanting::affordable(option,lapis,
                v.layout.enchant_player_level,m_inventory_ptr->get_mode()==Game_Mode::Creative);
            v.layout.enchant_names[static_cast<size_t>(i)] = option.available
                ? std::string(Enchanting::name(option.kind))+" "+std::to_string(option.level) : "No enchant";
            v.layout.enchant_costs[static_cast<size_t>(i)] = "LV "+std::to_string(option.required_level)+
                "  XP "+std::to_string(option.xp_cost)+"  L "+std::to_string(option.lapis_cost);
        }
        break;
    }
    case Block_Entity_Type::Infusion_Station: {
        v.title=tr("brew.title");
        const auto* e=m_container_session.get_entity();
        if(e&&Infusion::batch_layout(*e))
            v.layout=Panel_Layouts::infusion(e->brew_progress/Infusion::batch_seconds,
                e->cook_progress/Infusion::seconds,e->brew_charges,Infusion::plan(*e).count,k_hotbar_start);
        else v.layout=Panel_Layouts::furnace(own,0.f,0.f,true,offset,k_hotbar_start);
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
            v.slots.push_back(make_hud_slot(m_container_session.get_type()==Block_Entity_Type::Anvil?v.anvil_offer.result:m_container_session.peek_crafting_output()));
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

void Game::draw_container_overlay(const Game_Frame_View& frame) {
    if(!frame.ui || !frame.ui->panel) return;
    const auto& v=*frame.ui->panel;
    if(v.kind==Game_Panel_Frame::Kind::Inventory) return;
    const glm::vec2 cursor=get_cursor_position();
    const int w=m_window_ptr->get_width(),h=m_window_ptr->get_height();
    const int hovered=Hud::get_panel_slot_at(w,h,v.layout,cursor.x,cursor.y);
    m_hud_ptr->draw_panel_screen(w,h,m_renderer_ptr->get_texture_atlas(),v.layout,v.slots,hovered,
        v.carried?&*v.carried:nullptr,cursor.x,cursor.y,v.title);
    m_frame_input_targets.draft().panel.presented(v,w,h);
    // Запоминаем только действительно показанное предложение.
    m_frame_input_targets.draft().anvil_token=v.anvil_token;
    m_frame_input_targets.draft().anvil_generation=v.generation;
    m_frame_input_targets.draft().anvil_width=w; m_frame_input_targets.draft().anvil_height=h;
    if(v.layout.enchant_choices && v.layout.enchant_table_tier>0) {
        m_frame_input_targets.draft().enchant_offers=v.enchant_offers;
        m_frame_input_targets.draft().enchant_seed=v.enchant_seed;
        m_frame_input_targets.draft().enchant_tier=v.layout.enchant_table_tier;
        m_frame_input_targets.draft().enchant_size=v.layout.size;
        m_frame_input_targets.draft().enchant_width=w; m_frame_input_targets.draft().enchant_height=h;
        m_frame_input_targets.draft().enchant_generation=v.generation;
    }
}

void Game::container_click(bool right) {
    post_ui_action(Simulation_Ui_Action_Inbox::Kind::Container_Click, right);
}

void Game::record_diagnostic_inventory_edit(std::string_view before,std::string_view after) noexcept {
    if(!m_diagnostic_wal_enabled||m_diagnostic_wal.failed())return;
    try {
        if(before.empty()||after.empty())m_diagnostic_wal.stop();
        else if(before==after)return;
        else {
            if(!m_diagnostic_wal.active()) {
                const auto base=m_world_checkpoint.diagnostic_base();
                if(!base||!m_diagnostic_wal.begin(m_world_checkpoint.working().parent_path(),*base))
                    m_diagnostic_wal.stop();
            }
            if(m_diagnostic_wal.active())m_diagnostic_wal.record_inventory(before,after);
        }
    }catch(...){m_diagnostic_wal.stop();}
    if(m_diagnostic_wal.failed()) {
        try {LOG_WARN("Diagnostic WAL stopped: capture, storage or session limit failure; gameplay continues normally");}catch(...){}
    }
}

void Game::apply_container_click(const Simulation_Ui_Action_Inbox::Action& action) {
    const bool right = action.right;
    if(m_villages.trade_open()) {
        const Panel_View v=build_trade_panel();
        const glm::vec2 cursor{action.cursor_x, action.cursor_y};
        const int index=Hud::get_panel_slot_at(action.width,action.height,
            v.layout,cursor.x,cursor.y);
        if(index<0)return;
        const int id=v.layout.slots[static_cast<size_t>(index)].id;
        if(id>=700 && id<703) {
            std::string feedback;
            const bool committed=m_villages.trade(id-700,*m_inventory_ptr,feedback,diagnostic_inventory_observer(),this);
            if(committed)try { m_audio.play(Audio::Sound::Trade,glm::vec3(0),.8f,2,true); } catch (...) {}
            if(!feedback.empty())try { push_chat_message(feedback); } catch (...) {}
        } else if(id>=1000 && id<1000+static_cast<int>(Inventory::k_panel_slot_count)) {
            const size_t slot=static_cast<size_t>(id-1000);
            const bool shift=!right && action.shift;
            Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,[&](Inventory& i){
                if(shift)i.quick_move_panel(slot);
                else if(right)i.right_click_panel_slot(slot);
                else i.click_panel_slot(slot);
            });
        }
        return;
    }
    validate_world_container();
    if (!m_container_session.is_open()) return;
    if(m_freight_cargo && !freight_cargo_reachable()){close_container();return;}
    const Panel_View v = build_container_panel();
    const glm::vec2 cursor{action.cursor_x, action.cursor_y};
    if (m_container_session.get_type()==Block_Entity_Type::Enchanting_Table) {
        const int option_index = Hud::get_panel_enchant_button_at(action.width,
            action.height,v.layout,cursor.x,cursor.y);
        if (option_index>=0) {
            if (option_index>=3 || action.enchant_index!=option_index || !action.enchant_available) return;
            auto& chunks=*m_chunk_manager_ptr;
            const auto& p=m_open_container_pos;
            const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
            if (!chunks.is_chunk_loaded(c.x,c.y,c.z)) return;
            const int tier=Enchanting::tier_of(chunks.get_block_world(p.x,p.y,p.z));
            auto* table=m_container_session.get_entity_mutable();
            if (!table || tier!=action.enchant_tier || table!=std::as_const(chunks).get_block_entity(p.x,p.y,p.z) ||
                table->type!=Block_Entity_Type::Enchanting_Table || table->slots.size()!=2) return;
            const Enchanting::Offer expected{static_cast<Enchanting::Kind>(action.enchant_kind),action.enchant_level,
                action.enchant_required_level,action.enchant_xp_cost,action.enchant_lapis_cost,action.enchant_available};
            if (const auto accepted=Enchanting::purchase(table->slots[0],table->slots[1],*m_inventory_ptr,
                    tier,m_enchant_seed,option_index,action.enchant_seed,expected)) {
                award_advancement(Advancements::Id::Enchant);
                try { m_audio.play(Audio::Sound::Enchant,glm::vec3(0),.85f,3,true); } catch (...) {}
                try { push_chat_message(std::string("Enchanted: ")+Enchanting::name(accepted->kind)+" "+
                    std::to_string(accepted->level)); } catch (...) {}
            }
            return;
        }
    }

    const int index = Hud::get_panel_slot_at(action.width, action.height,
                                             v.layout, cursor.x, cursor.y);
    if (index < 0) return;
    const int id = v.layout.slots[static_cast<size_t>(index)].id;
    const size_t session_index = id == Panel_Layouts::Panel_Slot_Ids::k_container_output ? Container_Session::k_output_slot : static_cast<size_t>(id);
    const bool shift = !right && action.shift;
    if(m_container_session.get_type()==Block_Entity_Type::Anvil&&session_index==Container_Session::k_output_slot){
        auto& chunks=*m_chunk_manager_ptr;
        const auto& p=m_open_container_pos;
        const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
        if (!chunks.is_chunk_loaded(c.x,c.y,c.z) || chunks.get_block_world(p.x,p.y,p.z)!=Block_Types::Anvil ||
            m_container_session.get_entity()!=std::as_const(chunks).get_block_entity(p.x,p.y,p.z)) return;
        if(m_container_session.take_displayed_anvil_output(*m_inventory_ptr,shift,action.anvil_display_token)) {
            try { m_audio.play(Audio::Sound::Enchant,{},.65f,2,true); } catch (...) {}
            if(std::getenv("OPTICRAFT_CMDFILE")) LOG_INFO("[Anvil] Output taken");
        }
        return;
    }
    const bool crafting=m_container_session.has_output_slot()&&session_index==Container_Session::k_output_slot;
    const bool smelting=m_container_session.get_type()==Block_Entity_Type::Furnace&&session_index==Block_Entity_Slots::furnace_output;
    const int furnace_before=smelting?m_container_session.get_container_slot(Block_Entity_Slots::furnace_output).count:0;
    auto ingredients=[&](){int n=0;if(crafting)for(size_t i=0;i<m_container_session.get_container_slot_count();++i)n+=m_container_session.get_container_slot(i).count;return n;};
    int before=ingredients();
    const auto type=m_container_session.get_type();
    const auto* metered=!m_freight_cargo&&!m_carrier_cargo&&
        (shared_chest_entity(type)||type==Block_Entity_Type::Infusion_Station)?m_container_session.get_entity():nullptr;
    const auto meter_level=[&](){
        if(!metered)return -1;
        if(type==Block_Entity_Type::Infusion_Station)return Copper_Meter::infusion_fullness(*metered);
        return Copper_Meter::fullness(*metered,m_open_container_paired);
    };
    const int before_level=meter_level();
    if (shift) m_container_session.quick_move(session_index, *m_inventory_ptr, m_open_container_paired);
    else m_container_session.click_slot(session_index, *m_inventory_ptr, m_open_container_paired, right);
    if(metered&&meter_level()!=before_level){
        const auto world=make_chunk_world(*m_chunk_manager_ptr);
        m_logic.notify_chest_signal(world,m_open_container_pos);
        if(m_open_container_paired)
            m_logic.notify_chest_signal(world,m_open_container_pos+glm::ivec3(metered->paired_dx,0,metered->paired_dz));
    }
    if(m_freight_cargo)m_rail_carts.cargo_changed();
    if(crafting&&ingredients()<before)award_advancement(Advancements::Id::Craft);
    if(smelting&&m_container_session.get_container_slot(Block_Entity_Slots::furnace_output).count<furnace_before)
        award_advancement(Advancements::Id::Smelt);
    m_audio.play(crafting&&ingredients()<before?Audio::Sound::Craft:Audio::Sound::Click,glm::vec3(0),.45f,2,true);
}

bool Game::post_anvil_text(Simulation_Ui_Action_Inbox::Kind kind,char32_t codepoint){
    if(!m_frame_input_targets.shown().panel.kind || *m_frame_input_targets.shown().panel.kind!=Game_Panel_Frame::Kind::Container ||
       (!m_frame_input_targets.shown().panel.anvil_can_edit && !m_frame_input_targets.shown().panel.anvil_editing)) return false;
    Simulation_Ui_Action_Inbox::Action action;action.kind=kind;action.codepoint=codepoint;
    const auto result=m_ui_actions.post({m_frame_input_targets.shown().panel.generation},action);
    if(result==Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)
        LOG_WARN("Anvil text queue full: input not applied");
    return result==Simulation_Ui_Action_Inbox::Post_Result::Accepted;
}

bool Game::handle_anvil_name_input(){
    using K=Simulation_Ui_Action_Inbox::Kind;
    if(m_frame_input_targets.shown().panel.anvil_editing){
        if(m_input_ptr->is_key_pressed(GLFW_KEY_ESCAPE))post_anvil_text(K::Anvil_Cancel);
        else if(m_input_ptr->is_key_pressed(GLFW_KEY_ENTER)||m_input_ptr->is_key_pressed(GLFW_KEY_KP_ENTER))
            post_anvil_text(K::Anvil_Commit);
        return true;
    }
    if(m_frame_input_targets.shown().panel.anvil_can_edit && m_input_ptr->is_key_pressed(GLFW_KEY_R)){
        m_anvil_backspace_timer=0.f;post_anvil_text(K::Anvil_Begin);return true;
    }
    return false;
}

void Game::apply_anvil_text(const Simulation_Ui_Action_Inbox::Action& action){
    if(m_inventory_panel_open || !m_container_session.is_open() ||
       m_container_session.get_type()!=Block_Entity_Type::Anvil || m_villages.trade_open()) return;
    const auto item=m_container_session.get_container_slot(0);
    m_anvil_name_input.apply(action,m_ui_actions.ticket().generation,Anvil::target(item),
        [&]{return m_container_session.anvil_name().value_or(item.custom_name);},
        [&](const std::string& name){m_container_session.set_anvil_name(name);});
}

bool Game::recover_detached_container_cursor() noexcept {
    if(!m_container_session.has_detached_cursor())return true;
    if(!m_inventory_ptr)return false;
    try { return m_container_session.close(*m_inventory_ptr); }
    catch(...) { return false; } // Следующий шаг повторит только возврат предмета.
}

void Game::detach_world_container() {
    if(!m_open_world_container)return;
    m_container_session.detach_owner();
    m_open_world_container=false;
    m_open_container_peer_pos.reset();
    m_open_container_paired=nullptr;
    m_ui_actions.reset_session(); // Старые щелчки уже не принадлежат новой панели.
    m_anvil_name_input.cancel();
    if(m_chunk_manager_ptr)
        m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),std::nullopt);
    (void)recover_detached_container_cursor();
    publish_panel_state();
}

void Game::validate_world_container() {
    if(!m_open_world_container)return;
    if(!m_chunk_manager_ptr||!m_player_ptr){detach_world_container();return;}
    const auto player=m_player_ptr->get_position();
    const auto in_reach=[&](glm::ivec3 p){
        constexpr float k_open_radius=8.f;
        const auto delta=player-(glm::vec3(p)+glm::vec3(.5f));
        return glm::dot(delta,delta)<=k_open_radius*k_open_radius;
    };
    if(!in_reach(m_open_container_pos)&&
       (!m_open_container_peer_pos||!in_reach(*m_open_container_peer_pos))){
        detach_world_container();
        return;
    }
    const auto& chunks=std::as_const(*m_chunk_manager_ptr);
    const auto read=[&](glm::ivec3 p)->const Block_Entity*{
        const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
        if(!chunks.is_chunk_loaded(c.x,c.y,c.z))return nullptr;
        return chunks.get_block_entity(p.x,p.y,p.z);
    };
    const auto* primary=read(m_open_container_pos);
    if(!primary||primary!=m_container_session.get_entity()){
        detach_world_container();
        return;
    }
    if(m_open_container_peer_pos){
        const auto p=*m_open_container_peer_pos;
        const auto* peer=read(p);
        if(!peer||peer!=m_open_container_paired||
           p!=m_open_container_pos+glm::ivec3(primary->paired_dx,0,primary->paired_dz))
            detach_world_container();
    }
}

void Game::close_container() {
    if(m_sign_edit){m_sign_edit.reset();m_ui_actions.reset_session();return;}
    m_inventory_ptr->drop_carried_into_inventory();
    const bool was_open=m_container_session.is_open();
    const auto type=m_container_session.get_type();
    if (!m_container_session.close(*m_inventory_ptr)) {
        LOG_ERROR("Container cursor still owned by session; close deferred");
        return;
    }
    m_ui_actions.reset_session();
    m_anvil_name_input.cancel();
    if(was_open&&type==Block_Entity_Type::Signal_Chest&&m_chunk_manager_ptr)
        m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),std::nullopt);
    if(was_open)m_audio.play((type==Block_Entity_Type::Chest||type==Block_Entity_Type::Signal_Chest)?Audio::Sound::Chest:Audio::Sound::Click,glm::vec3(0),.55f,2,true);
    m_villages.close_trade();
    m_carrier_cargo.reset();
    m_freight_cargo.reset();
    m_open_container_paired = nullptr;
    m_open_world_container=false;
    m_open_container_peer_pos.reset();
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

void Game::reload_world(const std::string& generation_folder, std::unique_ptr<Dropped_Item_Manager> destination_drops,
                        Mobs_Update::Prepared_Pets destination_pets) {
    if (!park_simulation_for_lifecycle()) throw std::runtime_error("Unsafe dimension reload after simulation failure");
    m_iso_capture_ptr.reset();
    reset_audio_world();
    // Dimension reload replaces world-owned objects without calling close_world().
    // Invalidate both publication channels before releasing their source data.
    ++m_world_identity;
    m_frame_input_targets.invalidate();
    m_render_frame.invalidate();
    m_frame_view.invalidate();
    m_entity_frame.invalidate();
    m_world_frame.invalidate();
    m_prepared_chunk_exchange.invalidate();
    m_prepared_chunk_cache.clear();
    m_prepared_last_dirty=m_prepared_last_interactive=UINT64_MAX;
    m_prepared_chunk_pending=false;
    m_prepared_selected_keys.clear();
    m_prepared_selection_capacity=0;
    m_prepared_selection_epoch=m_prepared_selection_dirty=UINT64_MAX;
    m_prepared_selection_dimension=INT32_MIN;
    m_prepared_last_selection_time=m_prepared_last_capture_time={};
    m_world_resident_shared.reset();
    m_world_resident_epoch = UINT64_MAX;
    m_world_frame_last_tick = UINT64_MAX;
    m_minimap_entities.clear();
    m_gameplay_inputs.reset();
    m_ui_actions.reset_session();
    m_anvil_name_input.cancel();
    m_simulation_commands.reset_world(); // changing dimension invalidates queued commands
    if (m_input_ptr) m_input_ptr->reset_tick_input();
    m_tick.reset();
    m_simulation_tps.invalidate();
    m_player_next_attack_tick = m_next_projectile_tick = 0;
    m_bow_charge=m_drink_progress=0.f;m_use_slot=-1;m_use_item=Block_Types::Air;
    m_minimap_gpu_tiles.reset();
    m_vulkan_feed_lifecycle.resetWorld();
    if (m_renderer_ptr) m_renderer_ptr->reset_chunk_cache();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)dispatch_vulkan_lifecycle([this]{m_vulkan_game_mirror->detachWorld();});
    if(m_chunk_manager_ptr){
        m_chunk_manager_ptr->drain_gpu_generation_stop();
        m_chunk_manager_ptr->drain_gpu_claim_publications(true);
        m_chunk_manager_ptr->drain_deferred_gpu_claim_cancels(true);
        m_chunk_manager_ptr->drain_gpu_chunk_promotion_cancels();
        m_chunk_manager_ptr->drain_gpu_promotion_requests(true);
        m_chunk_manager_ptr->drain_gpu_promotion_commits(true);
        m_chunk_manager_ptr->drain_gpu_persistence_regions(true);
        m_chunk_manager_ptr->drain_retired_gpu_chunk_releases(true);
    }
#endif
    // A reload destroys the chunk namespace. Do not let old pending edits survive it.
    m_pending_portal_type.clear();
    m_pending_command_portal_type.clear();
    close_crypt_menu();
    if(generation_folder!=m_generation_folder){
        m_crypt_search.reset();
        m_crypts.abandon(); // Different terrain namespace: the assigned route may no longer exist.
    }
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
    m_potion_clouds.clear();
    m_potion_clouds_dirty=false;
    m_villages.clear();
    load_villagers();
    m_mobs.install_prepared_pets(std::move(destination_pets));
    {std::ifstream wild(dimension_data_file("wild_mobs"));if(wild)m_mobs.load_wild(wild);}
    {std::ifstream bosses(dimension_data_file("bosses"));if(bosses)m_mobs.load_bosses(bosses);}
    {std::ifstream carriers(dimension_data_file("carriers"));if(carriers)m_mobs.load_carriers(carriers);}
    load_rail_carts();
    load_row_boats();
    load_armor_stands();
    load_item_frames();
    load_sign_text();
    m_mobs.reset_timers();
    m_logic = Logic_Manager{};
    m_rain_cauldron_index.clear();
    m_covered_paths.clear();
    {std::ifstream logic(dimension_data_file("copper_logic"));
        if(logic&&!m_logic.load(logic))LOG_ERROR("Invalid Copper Logic snapshot; rebuilding from loaded blocks");}
    m_copper_visual_tick.reset();
    m_copper_visual_generation = 0;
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
    // Целевое измерение проверено до разрушения исходного мира.
    m_dropped_items_ptr=std::move(destination_drops);
    for (const glm::ivec3& position : m_chunk_manager_ptr->take_unloaded_chunk_positions()) {
        m_vulkan_feed_lifecycle.chunkUnloaded({(m_world_generator?static_cast<int32_t>(m_world_generator->get_dimension_id()):0), position.x, position.y, position.z}, m_vulkan_feed_source_generation);
    }
    m_chunk_manager_ptr.reset();
    {
        auto generator = std::make_shared<World_Generator>(generation_folder, m_world_settings.seed,
                                                         dimension_from_name(m_world_settings.dimension));
        generator->set_biome(biome_from_name(m_world_settings.biome));
        generator->set_generation_algorithm(m_world_settings.generation_algorithm);
        m_world_generator = std::move(generator);
    }
    m_mobs.set_biome_lookup([this](int x, int y, int z) { return m_world_generator->get_biome_name(x, y, z); });
    m_chunk_manager_ptr = std::make_unique<Chunk_Manager>(m_render_distance, m_simulation_backend_policy.allow_legacy_gpu_worldgen(),
        m_simulation_backend_policy.graphics_owned_legacy_worldgen());
    m_chunk_manager_ptr->set_block_change_listener([this](glm::ivec3 p,auto previous){block_change_tick_notice(p,previous);});
    m_chunk_manager_ptr->set_vulkan_primary(m_window_ptr->is_vulkan());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_chunk_manager_ptr->set_vulkan_worldgen(&m_vulkan_game_mirror->worldgenRuntime());
#endif
    // Пересоздание менеджера не должно сбрасывать дальность прорисовки к значению
    // по умолчанию — иначе выбранная в настройках дальность терялась при смене
    // пресета генерации (F6).
    m_chunk_manager_ptr->set_gpu_generation_cpu_radius(get_cpu_interaction_radius());
    apply_vertical_distance();
    m_chunk_manager_ptr->set_world_generator(m_world_generator);
    m_chunk_manager_ptr->set_texture_atlas(m_renderer_ptr->get_texture_atlas());
    m_chunk_manager_ptr->set_world_storage(m_world_file, m_world_generator->get_storage_key());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_vulkan_graphics_world.invokeOwner([this]{
        m_vulkan_game_mirror->attachWorld(*m_chunk_manager_ptr);
        const auto capacity=m_vulkan_game_mirror->cpuMirrorCapacity();
        m_vulkan_chunk_feed.setTrackedBudget(capacity);
        m_prepared_capacity.store(capacity,std::memory_order_release);
    });
    // New Chunk_Manager can now emit events with this exact generation. Older
    // producers must not adopt this token after a world reset.
    m_vulkan_feed_source_generation=m_vulkan_feed_lifecycle.generation();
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
    struct Combat_Damage { int damage;std::optional<glm::vec3> toward_attacker;std::optional<Potion_Info> projectile_effect{}; };
    struct Jellyfish_Sting { int damage; };
    struct Copper_Interact { glm::ivec3 position; };
    struct Copper_Placed { glm::ivec3 position; };
    struct Copper_Triggered { glm::ivec3 position; };
}
void Game::block_change_tick_notice(glm::ivec3 p,std::optional<Logic_Manager::Previous_Block> previous) {
    auto& chunks=*m_chunk_manager_ptr;
    const auto type=chunks.get_block_world(p.x,p.y,p.z);
    if(m_open_world_container&&(p==m_open_container_pos||m_open_container_peer_pos==p)){
        if(previous&&previous->first!=type)detach_world_container();
        else validate_world_container();
    }
    const auto shape=get_block_props(type).shape;
    if(shape!=Block_Shape::Sign&&shape!=Block_Shape::HangingSign){
        m_sign_text.erase(p);
        if(m_sign_edit && m_sign_edit->p==p)close_container();
    }
    // Подающее устройство читает квазипитание в момент настоящего NC.
    if(type==Cauldron_Logic::block||(previous&&previous->first==Cauldron_Logic::block))
        m_rain_cauldron_index.track(p,type==Cauldron_Logic::block);
    m_logic.notify_block_changed(p,type,chunks.get_block_meta_world(p.x,p.y,p.z),chunks,previous);
    // Schedule on the actual block commit, not on the player's placement
    // input. Converted paths are written after the edit journal drains.
    if((!previous||previous->first!=type)&&p.y>Config::world_min_y){
        const auto& props=get_block_props(type);
        if(props.is_solid&&props.shape==Block_Shape::None&&
           inspect_block_at(p.x,p.y-1,p.z)==Block_Types::Tamped_Path)
            m_covered_paths.push_back(p-glm::ivec3(0,1,0));
    }
    if(Color_Workshop::powder(type))m_falling_blocks.notify(p);
    else if(type==Block_Types::Water){
        // Wake concrete on fluid edits, including flowing water, in adjacent loaded cells.
        constexpr std::array<std::array<int,3>,6> offsets={{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,1,0},{0,-1,0}}};
        for(const auto& v:offsets){
            const auto q=p+glm::ivec3(v[0],v[1],v[2]);
            if(Color_Workshop::powder(chunks.get_block_world(q.x,q.y,q.z)))m_falling_blocks.notify(q);
        }
    }
}

void Game::play_copper_resonator(glm::ivec3 pos,unsigned note) {
    using B=Block_Types;
    using S=Audio::Sound;
    const auto below=m_chunk_manager_ptr->get_block_world(pos.x,pos.y-1,pos.z);
    const auto& support=get_block_props(below);
    const auto sound=below==B::Sand||below==B::Gravel?S::Resonator_Snare:
        below==static_cast<B>(260)?S::Resonator_Tick:
        support.effective_tool==Tool_Type::Axe?S::Resonator_Bass:
        support.effective_tool==Tool_Type::Pickaxe?S::Resonator_Drum:S::Resonator_Harp;
    const float factor=std::exp2(float(note)/12.f);
    m_audio.play(sound,glm::vec3(pos)+glm::vec3(.5f,1.f,.5f),.8f,2,false,factor);
    if(std::getenv("OPTICRAFT_CMDFILE"))
        LOG_INFO("[Copper Resonator] note="+std::to_string(note)+" timbre="+std::to_string(static_cast<unsigned>(sound)));
}

void Game::register_tick_systems() {
    m_tick.events().subscribe<Jellyfish_Sting>([this](const Jellyfish_Sting& e) {
        if(m_game_mode==Game_Mode::Survival && m_player_ptr->is_alive()){m_player_ptr->take_damage(e.damage);m_audio.play(Audio::Sound::Sting,glm::vec3(0),.85f,4,true);}
    });
    m_tick.events().subscribe<Combat_Damage>([this](const Combat_Damage& e) { apply_combat_damage(e.damage,e.toward_attacker,e.projectile_effect); });
    m_tick.events().subscribe<Thrown_Hit>([this](const Thrown_Hit& hit) {
        using B=Block_Types;
        auto& chunks=*m_chunk_manager_ptr;
        if(m_logic.has_echo_sensors()&&(Arrow_Ammo::arrow(hit.type)||hit.type==B::Snowball||hit.type==B::Egg||is_potion(hit.type))){
            const auto world=make_chunk_world(chunks);
            m_logic.notify_impact_vibration(world,hit.impact_origin.value_or(hit.position));
        }
        if(const auto& anchor=hit.button_anchor){
            const auto p=anchor->pos;
            auto world=make_chunk_world(chunks);
            if(world.loaded(p.x,p.y,p.z)&&world.type(p.x,p.y,p.z)==anchor->type&&
               (world.meta(p.x,p.y,p.z)&7u)==anchor->mount)
                m_logic.interact(world,p);
            return; // Стрела остаётся подбираемой на кнопке, второй предмет не создаётся.
        }
        if(const auto& impact=hit.signal_impact){
            const auto world=make_chunk_world(chunks);
            const bool accepted=m_logic.hit_signal_target(world,impact->cell,impact->level,Arrow_Ammo::arrow(hit.type));
            if(accepted&&std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO("[Signal Target] level "+std::to_string(impact->level));
        }
        const auto read=[&](glm::ivec3 p)->std::optional<B>{auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);if(!chunks.is_chunk_loaded(c.x,c.y,c.z))return {};return chunks.get_block_world(p.x,p.y,p.z);};
        const auto visible=[&](glm::vec3 from,glm::vec3 to){return Hostile_Extras::clear_segment(from,to,[&](glm::ivec3 p){auto b=read(p);return b&&!get_block_props(*b).is_solid;});};
        const bool survival=m_game_mode==Game_Mode::Survival;
        if(hit.type==B::Egg){
            try{m_audio.play(Audio::Sound::Snow,hit.position,.5f,2);}catch(...){}
            try{
                static thread_local std::mt19937 eggs(std::random_device{}());
                const unsigned count=Egg_Hatch::count(eggs());
                if(count){
                    const auto foot=Egg_Hatch::spot(hit.position,hit.direction,[&](glm::vec3 at){
                        const auto lo=glm::ivec3(glm::floor(at-glm::vec3(.16f,0,.16f)));
                        const auto hi=glm::ivec3(glm::floor(at+glm::vec3(.16f,.40f,.16f)));
                        for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
                            if(y<Config::world_min_y||y>Config::world_max_y)return false;
                            const auto b=read({x,y,z});
                            if(!b||get_block_props(*b).is_solid||*b==B::Lava||*b==B::Fire)return false;
                        }
                        return true;
                    });
                    if(foot&&m_mobs.hatch_chicks(*foot,count)&&std::getenv("OPTICRAFT_CMDFILE"))
                        LOG_INFO("[Egg] chicks " + std::to_string(count));
                }
            }catch(const std::bad_alloc&){}
            return;
        }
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
        if(Arrow_Ammo::arrow(hit.type)||hit.type==B::Snowball){
            const bool arrow=Arrow_Ammo::arrow(hit.type);
            const auto effect=Arrow_Ammo::effect(hit.type);
            const float damage=arrow?(hit.damage>0.f?hit.damage:6.f):1.f;
            m_audio.play(arrow?Audio::Sound::Hit:Audio::Sound::Snow,hit.position,.65f,2);
            if(hit.guardian){
                if(hit.entity&&m_mobs.trace_guardian_shot(hit.segment_start,hit.direction,hit.reach,1.f,m_dropped_items_ptr.get())>=0.f&&
                   std::getenv("OPTICRAFT_CMDFILE")) LOG_INFO("[Snow Guardian] Hostile hit");
                return;
            }
            if(hit.hostile){if(hit.entity&&survival&&!m_spectator&&m_player_ptr->is_alive())m_tick.events().emit(Combat_Damage{hit.automated?static_cast<int>(damage):4,-hit.direction,effect});return;}
            if(hit.entity){
                const float mob=m_mobs.aim(hit.segment_start,hit.direction,hit.reach);
                const float villager=m_world_settings.dimension=="overworld"?m_villages.aim(hit.segment_start,hit.direction,hit.reach):-1.f;
                if(villager>=0.f&&(mob<0.f||villager<=mob)){std::string feedback;m_villages.interact(false,true,hit.segment_start,{},survival,feedback,damage,effect);}
                else if(mob>=0.f){
                Mob_Interact_Input input;input.left_click=true;input.block_targets_entity=true;input.survival=survival;input.projectile_damage=damage;input.projectile_effect=effect;input.player=mob_view();input.player.position=hit.segment_start;
                apply_mob_result(m_mobs.interact(input,*m_dropped_items_ptr));}
                m_mobs.aim(tick_player_eye(),Game_Frame_View::vector3(m_simulation_step_view.look.front));
                if(m_world_settings.dimension=="overworld")m_villages.aim(tick_player_eye(),Game_Frame_View::vector3(m_simulation_step_view.look.front),Config::player_attack_reach);
            }else if(!hit.entity&&survival&&arrow)m_dropped_items_ptr->spawn({hit.type,1},hit.position,glm::vec3(0),.5f);
            return;
        }
        const auto potion=potion_of(hit.type);if(!potion)return;
        m_audio.play(Audio::Sound::Potion,hit.position,.75f,3);
        if(is_lingering(hit.type)){
            try{
                Lingering_Potion::Cloud cloud{hit.position,*potion};
                if(!Lingering_Potion::valid(cloud))return;
                m_potion_clouds.push_back(std::move(cloud));
                m_potion_clouds_dirty=true;
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Lingering] Cloud formed");
            }catch(const std::bad_alloc&){}
            return;
        }
        if(!hit.hostile||hit.automated){m_mobs.splash_potion(hit.position,Config::potion_splash_radius,*potion,visible);if(m_world_settings.dimension=="overworld")m_villages.splash_potion(hit.position,Config::potion_splash_radius,*potion,visible);}
        if(!m_player_ptr->is_alive()||m_spectator||(hit.hostile&&!hit.automated&&!survival))return;
        const auto feet=m_player_ptr->get_position();const float r=Config::player_width*.5f;
        const auto closest=glm::clamp(hit.position,feet-glm::vec3(r,0,r),feet+glm::vec3(r,m_player_ptr->get_height(),r));
        const float d=glm::distance(closest,hit.position);
        if(d<=Config::potion_splash_radius&&visible(hit.position,closest)){
            m_player_ptr->effects().apply(potion->effect,potion->duration*std::clamp(1.f-d/Config::potion_splash_radius,.25f,1.f),potion->amplifier);
            if(hit.hostile&&!hit.automated)m_tick.events().emit(Combat_Damage{3,{}});
        }
    });
    m_tick.events().subscribe<Copper_Interact>([this](const Copper_Interact& e) {
        auto world=make_chunk_world(*m_chunk_manager_ptr);
        world.play_resonator=[this](glm::ivec3 p,unsigned note){play_copper_resonator(p,note);};
        const bool resonator=world.type(e.position.x,e.position.y,e.position.z)==Block_Types::Copper_Resonator;
        if(m_logic.interact(world,e.position)&&!resonator)
            m_audio.play(Audio::Sound::Click,glm::vec3(e.position)+glm::vec3(.5f),.6f,2);
    });
    m_tick.events().subscribe<Copper_Placed>([this](const Copper_Placed& e) { m_logic.track(e.position); });
    m_tick.events().subscribe<Copper_Triggered>([this](const Copper_Triggered& e) {
        m_tnt.arm(e.position,m_tick.current_tick(),1);
    });
    using Phase = Tick_Phase;
    // Frontend threads may only post commands. Execute in the simulation's
    // input phase, ahead of gameplay systems, preserving FIFO and world epochs.
    m_tick.add("frontend_world_commands", Phase::Input, -110, [this](float) {
        auto commands=m_simulation_commands.take();
        for (size_t i=0;i<commands.size();++i) {
            auto& command=commands[i];
            if (!m_simulation_commands.is_current(command.generation)) break;
            execute_owned_command(command.line);
            if(m_dimension_transition.pending()) {
                // Do not execute commands intended for a different dimension.
                if(i+1<commands.size())try {push_chat_message("Remaining queued commands cancelled by dimension request.",true);}catch(...){}
                break;
            }
        }
    });
    // Capture before every tick, including catch-up ticks in the same frame.
    m_tick.add("player_visual_snapshot", Phase::Input, -100, [this](float) {
        m_previous_player_pose = current_player_pose();
        m_audio.beginTick();
    });
    m_tick.add("player_physics", Phase::Physics, 0, [this](float dt) { tick_player_physics(dt); });
    m_tick.add("covered_paths",Phase::Simulate,12,[this](float){
        if(!m_chunk_manager_ptr)return;
        const auto count=std::min(size_t(64),m_covered_paths.size());
        for(size_t i=0;i<count;++i){
            const auto p=m_covered_paths.front();
            const auto path=inspect_block_at(p.x,p.y,p.z),cover=inspect_block_at(p.x,p.y+1,p.z);
            if(!path||!cover){
                m_covered_paths.push_back(p);
            }else if(*path==Block_Types::Tamped_Path){
                const auto& prop=get_block_props(*cover);
                if(prop.is_solid&&prop.shape==Block_Shape::None&&
                   !m_chunk_manager_ptr->set_plant_block_world(p,Block_Types::Dirt,0))
                    m_covered_paths.push_back(p);
            }
            m_covered_paths.pop_front();
        }
    });
    m_tick.add("cauldron_rain",Phase::Simulate,13,[this](float){
        if(m_world_settings.dimension!="overworld")return;
        auto& world=*m_chunk_manager_ptr;
        const bool rain=m_weather.get_weather()==Weather::Rain;
        const auto read=[&](glm::ivec3 p)->std::optional<uint8_t>{
            if(inspect_block_at(p.x,p.y,p.z)!=Cauldron_Logic::block)return {};
            return world.get_block_meta_world(p.x,p.y,p.z);
        };
        const auto pick=[] {
            if(std::getenv("OPTICRAFT_CMDFILE")&&std::getenv("OPTICRAFT_CAULDRON_RAIN_SMOKE"))return true;
            static thread_local std::mt19937 rng(std::random_device{}());
            return std::uniform_int_distribution<unsigned>(0,4095)(rng)==0;
        };
        const auto exposed=[&](glm::ivec3 p){
            const auto* gen=world.world_generator();
            const auto biome=gen?gen->try_biome_id(p.x,p.y,p.z):std::optional<Biome_Id>{};
            if(!biome)return false;
            switch(*biome){
                case Biome_Id::Tundra:case Biome_Id::Ice_Fields:case Biome_Id::Snowy_Taiga:
                case Biome_Id::Cold_Desert:case Biome_Id::Desert:case Biome_Id::Stone_Desert:
                case Biome_Id::Badlands:return false;
                default:break;
            }
            return world.precipitation_open_column(p+glm::ivec3(0,1,0));
        };
        m_rain_cauldron_index.tick(m_tick.current_tick(),rain,read,pick,exposed,[&](glm::ivec3 p,uint8_t level){
            if(world.set_plant_block_world(p,Cauldron_Logic::block,level)&&std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO("[Rain Cauldron] level "+std::to_string(level)+" at "+std::to_string(p.x)+","+std::to_string(p.y)+","+std::to_string(p.z));
        });
    });
    m_tick.add("player_actions", Phase::Input, 0, [this](float dt) {
        m_input_ptr->begin_tick_input();
        m_mobs.advance_attack_cooldown(dt);
        m_tool_impulse_cooldown = std::max(0.0f, m_tool_impulse_cooldown - dt);
        // Retry even with UI open / actions disabled. A pending primary edit
        // must not be superseded by another player edit before cleanup.
        const bool clean=flush_broken_block_effects();
        retry_deferred_break_effects();
        if (clean && m_tick_player_actions && !is_container_open()) tick_player_actions(dt);
        else m_shield_guard.reset();
    });
    m_tick.add("target_refresh", Phase::Post, 90, [this](float) {
        m_mobs.aim(tick_player_eye(), tick_look_front());
        if (m_world_settings.dimension == "overworld") m_villages.aim(tick_player_eye(),tick_look_front(),Config::player_attack_reach);
    });
    m_tick.add("fishing", Phase::Post, 92, [this](float) { tick_fishing_line(); });
    m_tick.add("expedition_journal", Phase::Post, 94, [this](float) { tick_expedition();tick_crypt_expedition(); });
    m_tick.add("minimap", Phase::Post, 95, [this](float) {
        m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);
        if(!m_minimap.enabled||!minimap_item_allowed())return;
        Minimap::GpuTile gpuTile;Minimap::GpuCaveTile gpuCave;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if(m_simulation_step_view.vulkan){
            const int dim=static_cast<int>(m_world_generator->get_dimension_id());
            gpuTile=[this,dim](int x,int z,Minimap_Gpu_Inbox::Cells& tile){return m_minimap_gpu_tiles.request({dim,x,z,0,false},tile);};
            gpuCave=[this,dim](int x,int z,int y,Minimap_Gpu_Inbox::Cells& tile){return m_minimap_gpu_tiles.request({dim,x,z,y,true},tile);};
        }
#endif
        const auto mp=m_player_ptr->get_position();m_minimap.tick(*m_chunk_manager_ptr,mp,gpuTile,gpuCave);
        const int mx=int(std::floor(mp.x)),my=int(std::floor(mp.y)),mz=int(std::floor(mp.z));
        if(m_minimap.biome_info&&m_tick.current_tick()%20==0){const auto& dim=get_dimension_info(m_world_generator->get_dimension_id());if(dim.terrain==Terrain_Mode::Nether)m_minimap.information_biome=m_world_generator->get_biome_name(mx,my,mz);
            else if(dim.terrain!=Terrain_Mode::Noise)m_minimap.information_biome=dim.display_name;else if(auto biome=m_world_generator->try_biome_id(mx,my,mz))m_minimap.information_biome=biome_name(*biome);else m_minimap.information_biome="Biome: unknown";}
        if(m_minimap.light_info){int cx=Minimap::floor_div(mx,32),cy=Minimap::floor_div(my,32),cz=Minimap::floor_div(mz,32);auto* c=m_chunk_manager_ptr->get_chunk(cx,cy,cz);m_minimap.information_light=c?"Light: "+std::to_string(c->get_light(mx-cx*32,my-cy*32,mz-cz*32)):"Light: unknown";}
        if(m_minimap.time_info){int minutes=int(std::fmod(m_day_night_cycle.get_normalized_time()*24.f+6.f,24.f)*60.f);int hours=minutes/60;int display=m_minimap.time_12h?(hours%12?hours%12:12):hours;m_minimap.information_time="Time: "+std::to_string(display)+":"+(minutes%60<10?"0":"")+std::to_string(minutes%60)+(m_minimap.time_12h?(hours<12?" AM":" PM"):"");}
        if(m_minimap.angles_info)m_minimap.information_angles="Yaw "+std::to_string(int(m_simulation_step_view.look.yaw))+" Pitch "+std::to_string(int(m_simulation_step_view.look.pitch));
        m_minimap_entities.clear();
        if(m_minimap.radar&&!m_minimap.fair_play){
            m_mobs.minimap_positions(m_minimap_entities);
            if(m_world_settings.dimension=="overworld")m_villages.minimap_positions(m_minimap_entities);
            for(const auto& item:m_dropped_items_ptr->get_items()){
                if(m_minimap_entities.size()>=4096)break;
                if(item.collecting||item.shattered||item.stack.is_empty())continue;
                const auto p=glm::ivec3(glm::floor(item.position));
                const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(p.x,p.y,p.z);
                if(m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z))
                    m_minimap_entities.push_back({item.position,0xe84b4b,"Item",Minimap::Kind::Item});
            }
        }
    });
    // Capture at the end of entity/minimap work, before portal code may reload
    // the dimension. The render path consumes these values, never live managers.
    m_tick.add("beacons", Phase::Post, 96, [this](float){if((m_tick.current_tick()%20u)==0u)tick_beacons();});
    m_tick.add("survey_map",Phase::Post,96,[this](float){tick_survey_map();});
    m_tick.add("potion_clouds",Phase::Post,95,[this](float){
        for(auto& cloud:m_potion_clouds){
            if(!inspect_block_at(int(std::floor(cloud.center.x)),int(std::floor(cloud.center.y)),
                                 int(std::floor(cloud.center.z))))continue;
            m_potion_clouds_dirty=true;
            if(!cloud.advance())continue;
            const auto apply=[&](glm::vec3 feet,float height,Status_Effects& effects,bool player){
                if(cloud.apply(feet,height,effects,player)&&std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO("[Lingering] Effect applied at age " + std::to_string(cloud.age));
            };
            const auto visit=[&](glm::vec3 feet,float height,Status_Effects& effects){apply(feet,height,effects,false);};
            try{
                if(!m_spectator&&m_player_ptr->is_alive())
                    apply(m_player_ptr->get_position(),m_player_ptr->get_height(),m_player_ptr->effects(),true);
                m_mobs.visit_cloud_targets(visit);
                if(m_world_settings.dimension=="overworld")m_villages.visit_cloud_targets(visit);
            }catch(const std::bad_alloc&){}
        }
        std::erase_if(m_potion_clouds,[](const auto& cloud){return !cloud.alive();});
    });
    m_tick.add("entity_frame_publish", Phase::Post, 97, [this](float) {
        std::vector<Minimap::Marker> markers;
        if (m_minimap.enabled && m_minimap.radar && !m_minimap.fair_play && minimap_item_allowed())
            markers = std::move(m_minimap_entities);
        auto bars = m_mobs.boss_bars(m_player_ptr->get_position());
        auto items = m_dropped_items_ptr->capture_visual(*m_chunk_manager_ptr);
        std::vector<OptiCraft::Vulkan::EntityDraw> draws;
        std::vector<Mob::GL_Draw> gl_draws;
        std::vector<Mob_Effect_Source> effects;
        const Shader unused_shader;
        const glm::vec3 eye=tick_player_eye();
        glm::vec3 front=tick_look_front();
        if(glm::dot(front,front)<1.e-8f) front=glm::vec3(0,0,-1);
        const glm::vec3 up=std::abs(front.y)>.99f?glm::vec3(0,0,1):glm::vec3(0,1,0);
        const glm::mat4 view=glm::lookAt(eye,eye+front,up);
        const glm::mat4 identity(1.f);
        const auto packed_light=[this](float x,float y,float z) {
            const auto sample=glm::ivec3(glm::floor(glm::vec3(x,y+.65f,z)));
            return m_chunk_manager_ptr->get_packed_light_world(sample.x,sample.y,sample.z);
        };
        const auto capture_entities=[&] {
            m_mobs.render(unused_shader,view,identity,1.f,nullptr,&effects);
            if(m_world_settings.dimension=="overworld")
                m_villages.render(unused_shader,view,identity,1.f,nullptr,&effects);
        };
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if(m_simulation_step_view.vulkan) {
            const Mob::EntitySink capture=[&](OptiCraft::Vulkan::EntityDraw&& d) {
                d.pose.options[3]=1.f+float(packed_light(d.pose.model[12],d.pose.model[13],d.pose.model[14]));
                draws.push_back(std::move(d));
            };
            const Mob::ScopedEntitySink active(capture);
            capture_entities();
        } else
#endif
        {
            const Mob::GL_Entity_Sink capture=[&](Mob::GL_Draw&& d) {
                d.world_light=int(packed_light(d.transform[3].x,d.transform[3].y,d.transform[3].z));
                gl_draws.push_back(std::move(d));
            };
            const Mob::Scoped_GL_Entity_Sink active(capture);
            capture_entities();
        }
        for(const auto& cloud:m_potion_clouds)if(cloud.active()){
            const auto distance=cloud.center-eye;
            if(glm::dot(distance,distance)>96.f*96.f)continue;
            Status_Effects trail;trail.apply(cloud.effect.effect,.5f,cloud.effect.amplifier);
            effects.push_back({std::move(trail),cloud.center,.38f,cloud.radius(),true});
        }
        // All copper logic and chunk-shape queries execute on the simulation
        // owner. The render path receives only cells, shapes and power levels.
        const glm::ivec3 copper_center(glm::floor(tick_player_eye()));
        const auto candidates=m_logic.nearby_powered_wires(
            copper_center,Copper_Wire_Visual::radius,Copper_Wire_Visual::budget);
        std::vector<Copper_Wire_Frame::Wire> copper_wires;
        if(!candidates.empty()) {
            const auto world=make_chunk_world(*m_chunk_manager_ptr);
            const auto read=[&](glm::ivec3 cell) {
                return world.loaded(cell.x,cell.y,cell.z)
                    ? world.type(cell.x,cell.y,cell.z) : Block_Types::Air;
            };
            const auto meta=[&](glm::ivec3 cell)->uint8_t {
                return world.loaded(cell.x,cell.y,cell.z)
                    ? world.meta(cell.x,cell.y,cell.z) : 0;
            };
            copper_wires=Copper_Wire_Frame::capture(candidates,read,meta,
                [](Block_Types type){ return Logic_Manager::is_wire(type); },
                [](uint8_t mount, glm::ivec3 cell, const auto& read, const auto& meta) {
                    return wire_shape_meta(mount,cell,read,meta);
                });
        }
        const bool underwater=is_camera_underwater(tick_player_eye());
        auto mob_name_label=m_mobs.target_name_label();
        if(mob_name_label){
            // The named mob must be aimed at and the label itself must not show through a wall.
            const auto to_label=mob_name_label->anchor-eye;
            const float len=glm::length(to_label);
            const auto view_block=Raycast::cast(eye,front,Config::player_attack_reach,*m_chunk_manager_ptr);
            if(len<.01f || Raycast::cast(eye,to_label/len,len,*m_chunk_manager_ptr).hit ||
               (view_block.hit && view_block.distance<=mob_name_label->aim_distance))mob_name_label.reset();
        }
        // HUD, skeletons, world overlays and water state belong to one tick.
        m_entity_frame.publish(m_tick.total_ticks(),std::move(markers),
            std::move(bars),std::move(items),std::move(draws),std::move(effects),
            std::move(copper_wires),underwater,std::move(gl_draws),m_world_identity,Tick::SECONDS,
            std::chrono::steady_clock::now(),std::move(mob_name_label));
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
        Chunk_Manager::Furnace_Audio_Batch audio;audio.listener=tick_player_eye();
        m_chunk_manager_ptr->update_block_entities(dt,m_audio.available()&&m_audio.volume()>0.f?&audio:nullptr);
        for(unsigned i=0;i<audio.count;++i){
            const auto& e=audio.events[i];
            const auto pos=glm::vec3(e.position)+glm::vec3(.5f);
            if(e.record_track>=0){
                if((!m_active_record||*m_active_record!=e.position||!m_audio.recordPlaying())&&
                   m_audio.playRecord(unsigned(e.record_track),pos))m_active_record=e.position;
            }else m_audio.play(e.completed?Audio::Sound::Furnace:Audio::Sound::Ignite,pos,.65f,1);
        }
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
        m_mobs.damage_environment(m_player_ptr->get_position(),*m_chunk_manager_ptr,*m_dropped_items_ptr);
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
        apply_mob_result(m_mobs.update_tick(dt, mob_view(), *m_chunk_manager_ptr, *m_dropped_items_ptr));
    });
    m_tick.add("villages", Phase::Simulate, 24, [this](float dt) {
        if (m_world_settings.dimension != "overworld" || m_dimension_landing) return;
        const auto hostiles=m_mobs.hostile_positions();
        const auto village_result=m_villages.tick(dt,m_player_ptr->get_position(),
            m_day_night_cycle.get_normalized_time()>=Config::night_start_normalized,
            *m_chunk_manager_ptr,m_mobs.navigation(),hostiles,
            [this](const glm::vec3& from,float radius,float damage) {
                return m_mobs.damage_hostile_near(from,radius,damage,*m_dropped_items_ptr);
            },m_player_ptr->effects().visibility_factor(),m_crops_ptr.get());
        if (m_dropped_items_ptr) for (const auto& [position,item]:village_result.farm_drops)
            m_dropped_items_ptr->spawn_from_mob(position,item);
        if (m_dropped_items_ptr) for(const auto& shot:village_result.snow_shots)
            if(m_dropped_items_ptr->spawn_thrown({Block_Types::Snowball,1},shot.origin,shot.velocity,false,1.f,false,true)&&
               std::getenv("OPTICRAFT_CMDFILE")) LOG_INFO("[Snow Guardian] Snowball");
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
            m_world_settings.dimension=="overworld" && m_weather.get_weather()==Weather::Rain,
            [this](glm::ivec3 p){return m_player_ptr->intersects_block_aabb(p.x,p.y,p.z);});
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
        // Wake before pistons/hoppers can inspect physical items. A failed wake
        // cannot be treated as absence of a body in the loaded chunk.
        if(m_dropped_items_ptr&&!m_dropped_items_ptr->refresh_residency(*m_chunk_manager_ptr))return;
        auto logic_world = make_chunk_world(*m_chunk_manager_ptr);
        const auto* copper_chunks=m_chunk_manager_ptr.get();
        logic_world.wire_world_scope=copper_chunks;
        logic_world.resident_type=[copper_chunks](int x,int y,int z){
            return copper_chunks->get_loaded_block_world(x,y,z);
        };
        logic_world.resident_meta=[copper_chunks](int x,int y,int z){
            return copper_chunks->get_block_meta_world(x,y,z);
        };
        logic_world.wire_resident_version=[copper_chunks]{return copper_chunks->copper_resident_version();};
        logic_world.wire_chunk_version=[copper_chunks](glm::ivec3 c){return copper_chunks->copper_chunk_version(c);};
        logic_world.play_resonator=[this](glm::ivec3 p,unsigned note){play_copper_resonator(p,note);};
        logic_world.pressure_signals=[this](std::span<const Pressure_Plate::Probe> probes,
                                            std::span<uint8_t> signals){
            if(probes.empty())return;
            using Key=std::array<int,3>;
            struct Contact_Count {unsigned living=0,all=0;};
            std::vector<Contact_Count> counts(probes.size());
            glm::ivec3 lo=probes.front().cell,hi=lo;
            bool accepts_items=false,has_threads=false;
            for(size_t i=0;i<probes.size();++i){
                const auto& sample=probes[i];
                const auto p=sample.cell;
                lo=glm::min(lo,p);hi=glm::max(hi,p);
                accepts_items|=sample.kind!=Pressure_Plate::Kind::Living;
                has_threads|=sample.thread;
            }
            const auto sample=[&](glm::vec3 feet,float radius,bool living){
                // Only request-local bounds and lookups for active entities;
                // no resident chunk scan or per-plate entity enumeration.
                if(feet.x+radius<lo.x||feet.x-radius>=hi.x+1||
                   feet.z+radius<lo.z||feet.z-radius>=hi.z+1||
                   feet.y<lo.y-.015f||feet.y>hi.y+.25f)return;
                Pressure_Plate::contacts(feet,radius,[&](glm::ivec3 p){
                    // Logic_Manager emits due plates in resident key order,
                    // so body contacts need no per-plate tree allocation.
                    const Key key={p.x,p.y,p.z};
                    const auto it=std::lower_bound(probes.begin(),probes.end(),key,
                        [](const auto& probe,const Key& needle){
                            return Key{probe.cell.x,probe.cell.y,probe.cell.z}<needle;
                        });
                    if(it==probes.end()||it->cell!=p)return;
                    if(has_threads&&!Pressure_Plate::overlaps(p,feet,radius,
                        it->thread?0.f:.125f,it->thread?(5.f/32.f):.25f))return;
                    const auto i=static_cast<size_t>(it-probes.begin());
                    if(!living&&probes[i].kind==Pressure_Plate::Kind::Living)return;
                    auto& n=counts[i];
                    if(n.all<150u)++n.all;
                    if(living&&n.living<150u)++n.living;
                },has_threads?0.f:.125f);
            };
            if(!m_spectator&&m_player_ptr&&m_player_ptr->is_alive())
                sample(m_player_ptr->get_position(),Config::player_width*.5f,true);
            const auto living=[&](glm::vec3 p,float r){sample(p,r,true);};
            m_mobs.visit_pressure_bodies(living);
            if(m_world_settings.dimension=="overworld")m_villages.visit_pressure_bodies(living);
            for(const auto& stand:m_armor_stands.stands())sample(stand.base(),.25f,true);
            if(accepts_items){
                if(m_dropped_items_ptr)for(const auto& item:m_dropped_items_ptr->get_items())
                    if(!item.collecting&&!item.shattered)sample(item.position,Config::dropped_item_size*.5f,false);
                for(const auto& cart:m_rail_carts.carts())sample(cart.position(),.48f,false);
                for(const auto& boat:m_row_boats.boats())sample(boat.position,Row_Boats::radius,false);
            }
            for(size_t i=0;i<signals.size();++i)
                signals[i]=Pressure_Plate::level(probes[i].kind,counts[i].living,counts[i].all);
        };
        using Detector_Cart=std::pair<std::array<int,3>,const Block_Entity*>;
        std::vector<Detector_Cart> detector_carts;
        m_rail_carts.visit_detectors(
            [&](glm::ivec3 p){return inspect_block_at(p.x,p.y,p.z);},
            [&](glm::ivec3 p,const auto& cart){
                detector_carts.emplace_back(std::array{p.x,p.y,p.z},cart.cargo.get());
            });
        std::ranges::sort(detector_carts,{},&Detector_Cart::first);
        logic_world.detector_cart_signal=[&](glm::ivec3 p)->std::optional<int>{
            const auto sample=std::ranges::equal_range(detector_carts,std::array{p.x,p.y,p.z},{},&Detector_Cart::first);
            if(sample.empty())return {};
            int power=0;
            for(const auto& e:sample)if(e.second)power=std::max(power,Copper_Meter::fullness(*e.second));
            return power;
        };

        if(!m_item_frames.frames().empty())
            logic_world.item_frame_signal=[this](glm::ivec3 support,glm::ivec3 outward){
                return m_item_frames.comparator_signal(support,outward);
            };
        { // One copper simulation step per fixed game tick.
            auto& chunks=*m_chunk_manager_ptr;
            logic_world.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
                std::vector<std::pair<glm::ivec3,Block_Types>> writes;
                std::vector<uint8_t> metadata;
                try {
                    writes.reserve(edits.size());metadata.reserve(edits.size());
                    for(const auto& e:edits){writes.emplace_back(e.pos,e.type);metadata.push_back(e.meta);}
                } catch (const std::bad_alloc&) { return false; }
                return chunks.set_piston_blocks_world(writes,metadata);
            };
            logic_world.prepare_piston_drops=[&](const std::vector<Logic_Manager::Block_Edit>& edits,
                                                std::function<void()>& commit){
                if(!m_dropped_items_ptr)return true;
                try {
                    std::vector<std::pair<glm::ivec3,Block_Types>> blocks;
                    blocks.reserve(edits.size());
                    for(const auto& e:edits)blocks.emplace_back(e.pos,Logic_Manager::item_of(e.type));
                    return m_dropped_items_ptr->prepare_piston_drops(blocks,commit);
                }catch(const std::bad_alloc&){return false;}
            };
            // Stage all impacted bodies before writing blocks, then commit.
            logic_world.piston_entities=[&](const std::vector<Logic_Manager::Block_Edit>& edits,
                    const std::vector<Piston_Entities::Moving_Cell>& moving,glm::ivec3 motion,bool rail_rider_staged,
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
                if(!rail_rider_staged&&!m_spectator&&m_player_ptr&&m_player_ptr->is_alive()){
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
            logic_world.piston_rail_carts=[this](const std::vector<Logic_Manager::Block_Edit>& edits,
                    std::span<const glm::ivec3> rails,glm::ivec3 motion,bool& rider_staged,std::function<void()>& commit){
                try{
                    const auto read=[&](glm::ivec3 q)->std::optional<Block_Types>{
                        const auto e=std::find_if(edits.begin(),edits.end(),[&](const auto& b){return b.pos==q;});
                        return e==edits.end()?inspect_block_at(q.x,q.y,q.z):std::optional(e->type);
                    };
                    std::vector<Rail_Carts::Rail_Move> staged;
                    const auto seat_clear=[&](glm::vec3 seat){
                        using namespace Piston_Entities;
                        if(m_spectator||!m_player_ptr||!m_player_ptr->is_alive())return false;
                        return clear_box(feet_box(seat,Config::player_width*.5f,m_player_ptr->get_height()),
                            [&](glm::ivec3 q){
                                const auto t=read(q);
                                return !t||*t==Block_Types::Piston_Head||get_block_props(*t).is_solid;
                            });
                    };
                    if(!m_rail_carts.prepare_rail_move(rails,motion,read,staged,seat_clear))return false;
                    std::optional<glm::vec3> rider_seat;
                    for(const auto& move:staged)if(move.ridden)rider_seat=move.seat();
                    if(!staged.empty())commit=[this,moved=std::move(staged),rider_seat]{
                        m_rail_carts.commit_rail_move(moved);
                        if(rider_seat)m_player_ptr->set_position(*rider_seat);
                    };
                    rider_staged=rider_seat.has_value();
                    return true;
                }catch(const std::bad_alloc&){return false;}
            };
            std::optional<Dropped_Item_Manager::Hopper_Index> hopper_index;
            logic_world.update_hoppers=[&](const std::function<bool(glm::ivec3)>& powered,
                                                  const std::function<void(glm::ivec3)>& chest_changed){
                const auto read=[&](glm::ivec3 p){return inspect_block_at(p.x,p.y,p.z);};
                const auto collect_loose=[&](glm::ivec3 p,Block_Entity& entity){
                    if(!m_dropped_items_ptr)return false;
                    if(!hopper_index)hopper_index=m_dropped_items_ptr->hopper_index();
                    return m_dropped_items_ptr->collect_hopper(p,entity,*hopper_index);
                };
                // Index once for this tick; stationary hoppers keep their ordinary
                // ordering, powered lock and cooldown when pulling from a cart.
                using Mobile_Cargo=std::map<std::array<int,3>,Block_Entity*>;
                std::optional<Mobile_Cargo> mobile_cargo;
                const auto cargo_at=[&](glm::ivec3 q)->Block_Entity*{
                    if(!mobile_cargo){
                        Mobile_Cargo entries;
                        m_rail_carts.visit_cargo(read,[&](glm::ivec3 p,Rail_Carts::Cart& c){
                            entries.try_emplace({p.x,p.y,p.z},c.cargo.get());
                        });
                        mobile_cargo.emplace(std::move(entries));
                    }
                    const auto it=mobile_cargo->find({q.x,q.y,q.z});
                    return it==mobile_cargo->end()?nullptr:it->second;
                };
                chunks.update_hoppers(powered,[&](glm::ivec3 p,Block_Entity& entity){
                    if(auto* cargo=cargo_at(p+glm::ivec3(0,1,0));cargo&&Hopper::pull(*cargo,entity)){
                        m_rail_carts.cargo_changed();return true;
                    }
                    return collect_loose(p,entity);
                },{
                    [&](glm::ivec3 p,Block_Entity& src){
                        if(!m_crops_ptr)return false;
                        const auto level=Farming_Rules::composter_level(chunks.get_block_meta_world(p.x,p.y,p.z));
                        return Compost_Transfer::feed_from_hopper(src,level,[&](Block_Types item){
                            return m_crops_ptr->use_composter(p,item,chunks)==Crop_Manager::Compost_Result::Fed;
                        });
                    },
                    [&](glm::ivec3 p,Block_Entity& dst){
                        if(!m_crops_ptr)return false;
                        const auto level=Farming_Rules::composter_level(chunks.get_block_meta_world(p.x,p.y,p.z));
                        return Compost_Transfer::collect_into_hopper(dst,level,[&]{
                            return m_crops_ptr->use_composter(p,Block_Types::Air,chunks)==Crop_Manager::Compost_Result::Collected;
                        });
                    }
                },chest_changed,[&](glm::ivec3 target,Block_Entity& source){
                    auto* cargo=cargo_at(target);
                    if(!cargo||!Hopper::push(source,*cargo,false,Smelting_Registry::get_instance()))return false;
                    m_rail_carts.cargo_changed();
                    return true;
                });
                m_rail_carts.collect(read,[&](glm::ivec3 p,Block_Entity& dst){
                    try{
                        const auto above=p+glm::ivec3(0,1,0);
                        const auto block=read(above);
                        if(!block)return false;
                        const auto type=block_entity_type_for(*block);
                        if(Hopper::storage(type)||type==Block_Entity_Type::Furnace||type==Block_Entity_Type::Infusion_Station){
                            if(auto* src=chunks.get_block_entity(above.x,above.y,above.z);src&&src->type==type){
                                auto* first=src;
                                Block_Entity* second=nullptr;
                                if(shared_chest_entity(type)&&src->has_pair()){
                                    const auto other=above+glm::ivec3(src->paired_dx,0,src->paired_dz);
                                    if(read(other)==block){
                                        auto* pair=chunks.get_block_entity(other.x,other.y,other.z);
                                        if(pair&&pair!=src&&pair->type==type&&pair->paired_dx==-src->paired_dx&&
                                           pair->paired_dz==-src->paired_dz){
                                            second=pair;
                                            if(Hopper::paired_partner_first(logic_world.meta(above.x,above.y,above.z),
                                                                           logic_world.meta(other.x,other.y,other.z),
                                                                           src->paired_dx,src->paired_dz))
                                                std::swap(first,second);
                                        }
                                    }
                                }
                                if(Hopper::pull(*first,dst)||(second&&Hopper::pull(*second,dst)))return true;
                            }
                        }
                        return !get_block_props(*block).is_solid&&collect_loose(p,dst);
                    }catch(const std::bad_alloc&){return false;}
                });
            };
            std::optional<Copper_Automation::Daylight_Curve> daylight_sample;
            const auto& logic_dimension=m_world_generator->get_dimension();
            if(logic_dimension.id==Dimension_Id::End){
                // Постоянное небо Разлома для датчиков; графика остаётся прежней.
                logic_world.daylight_signal=[&](glm::ivec3 p,bool inverse){
                    const int sky=chunks.get_rift_sensor_sky(p);
                    return inverse?15-sky:sky;
                };
            }else if(logic_dimension.has_sky_light){
                logic_world.daylight_signal=[&](glm::ivec3 p,bool inverse){
                    if(!daylight_sample)daylight_sample=Copper_Automation::daylight_curve(
                        m_day_night_cycle.get_normalized_time(),
                        logic_dimension.id==Dimension_Id::Overworld&&m_weather.get_weather()==Weather::Rain);
                    const int sky=chunks.get_packed_light_world(p.x,p.y,p.z)>>4;
                    return daylight_sample->signal(sky,inverse);
                };
            }
            // Без неба периодического пересчёта нет: meta датчика сохраняется.
            std::optional<std::vector<Copper_Logic_Key>> arrow_buttons;
            logic_world.button_has_arrow=[&](glm::ivec3 p){
                if(!arrow_buttons){
                    arrow_buttons.emplace();
                    if(m_dropped_items_ptr)for(const auto& item:m_dropped_items_ptr->get_items()){
                        if(!item.button_anchor||item.shattered||item.collecting)continue;
                        const auto& a=*item.button_anchor;
                        const auto q=a.pos;
                        if(logic_world.loaded(q.x,q.y,q.z)&&logic_world.type(q.x,q.y,q.z)==a.type&&
                           (logic_world.meta(q.x,q.y,q.z)&7u)==a.mount)
                            arrow_buttons->push_back({q.x,q.y,q.z});
                    }
                    std::sort(arrow_buttons->begin(),arrow_buttons->end());
                }
                return std::binary_search(arrow_buttons->begin(),arrow_buttons->end(),
                                          Copper_Logic_Key{p.x,p.y,p.z});
            };
            logic_world.fire_actuator=[&](glm::ivec3 p,Block_Types t,uint8_t meta)->Logic_Manager::Actuator_Result{
                auto* e=chunks.get_block_entity(p.x,p.y,p.z);
                if(!e||e->type!=block_entity_type_for(t))return false;
                const auto click=[&](float volume) noexcept {
                    try { m_audio.play(Audio::Sound::Click,glm::vec3(p)+glm::vec3(.5f),volume,1); }
                    catch(...) { } // audio is not part of the committed item transaction
                };
                if(t==Block_Types::Copper_Assembler){
                    const auto d=Copper_Automation::direction(meta),q=p+d;
                    if(q.y<Config::world_min_y||q.y>Config::world_max_y)return true;
                    if(!logic_world.loaded(q.x,q.y,q.z))return false;
                    const auto target=chunks.get_block_world(q.x,q.y,q.z);
                    Logic_Manager::Actuator_Result receipt{false};
                    const bool result=Copper_Assembler::fire(*e,[&](const auto& grid){
                        return Recipe_Registry::get_instance().match(grid);
                    },[&](std::span<const Item_Stack> output){
                        auto* dest=chunks.get_block_entity(q.x,q.y,q.z);
                        std::optional<Block_Entity> staged,staged_pair;
                        Block_Entity* pair=nullptr;
                        if(dest&&dest!=e&&dest->type==block_entity_type_for(target)&&Hopper::storage(dest->type)){
                            staged=*dest;
                            if(shared_chest_entity(dest->type)&&dest->has_pair()){
                                const auto other=q+glm::ivec3(dest->paired_dx,0,dest->paired_dz);
                                if(!logic_world.loaded(other.x,other.y,other.z))return false;
                                pair=chunks.get_block_entity(other.x,other.y,other.z);
                                if(pair&&pair!=dest&&pair->type==dest->type&&pair->paired_dx==-dest->paired_dx&&
                                   pair->paired_dz==-dest->paired_dz&&logic_world.type(other.x,other.y,other.z)==target)
                                    staged_pair=*pair;
                            }
                        }
                        std::array<Item_Stack,2> remaining{};
                        size_t count=0;
                        bool chest_inserted=false;
                        const bool partner_first=[&]{
                            if(!staged_pair)return false;
                            const auto q_other=q+glm::ivec3(dest->paired_dx,0,dest->paired_dz);
                            return Hopper::paired_partner_first(logic_world.meta(q.x,q.y,q.z),
                                                               logic_world.meta(q_other.x,q_other.y,q_other.z),
                                                               dest->paired_dx,dest->paired_dz);
                        }();
                        const bool into_chest=staged&&shared_chest_entity(staged->type);
                        for(auto item:output){
                            const auto old_count=item.count;
                            if(partner_first)Hopper::insert_stack(item,*staged_pair);
                            if(staged&&!item.is_empty()){
                                if(staged->type==Block_Entity_Type::Copper_Assembler)
                                    while(Hopper::insert_assembler(item,*staged)){}
                                else Hopper::insert_stack(item,*staged);
                            }
                            if(!item.is_empty()&&staged_pair&&!partner_first)Hopper::insert_stack(item,*staged_pair);
                            if(into_chest&&(item.is_empty()||item.count<old_count))chest_inserted=true;
                            if(!item.is_empty())remaining[count++]=std::move(item);
                        }
                        std::function<void()> publish_drops;
                        if(count){
                            if(!m_dropped_items_ptr)return false;
                            const glm::vec3 dir(d);
                            const auto from=glm::vec3(p)+glm::vec3(.5f)+dir*.72f-glm::vec3(0,.125f,0);
                            if(!m_dropped_items_ptr->prepare_stack_batch({remaining.data(),count},from,
                                 dir*2.f+glm::vec3(0,.2f,0),.5f,publish_drops))return false;
                        }
                        if(publish_drops)publish_drops();
                        // Публикуем слотами: размер вектора не меняется. Открытая панель
                        // продолжает читать те же записи. Этот этап не выделяет память.
                        const auto apply=[](Block_Entity& to,Block_Entity& from){
                            for(size_t j=0;j<to.slots.size();++j)to.slots[j]=std::move(from.slots[j]);
                        };
                        if(staged)apply(*dest,*staged);
                        if(staged_pair)apply(*pair,*staged_pair);
                        if(chest_inserted){
                            receipt.container=q;
                            if(staged_pair)receipt.paired_container=q+glm::ivec3(dest->paired_dx,0,dest->paired_dz);
                        }
                        return true;
                    });
                    receipt.finished=result;
                    if(result)click(.6f);
                    return receipt;
                }
                std::array<size_t,9> choices{};size_t count=0;
                for(size_t i=0;i<e->slots.size()&&i<choices.size();++i)if(!e->slots[i].is_empty())choices[count++]=i;
                if(!count){click(.4f);return true;}
                static thread_local std::mt19937 rng(std::random_device{}());
                const auto selected=choices[std::uniform_int_distribution<size_t>(0,count-1)(rng)];
                auto& stack=e->slots[selected];
                const auto d=Copper_Automation::direction(meta),target=p+d;
                if(target.y<Config::world_min_y||target.y>Config::world_max_y)return true;
                if(!logic_world.loaded(target.x,target.y,target.z))return false;
                const auto target_type=chunks.get_block_world(target.x,target.y,target.z);
                if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Dynamite){
                    if(target_type!=Block_Types::Air)return true;
                    try{
                        if(!m_tnt.place_and_arm(target,m_tick.current_tick(),Tnt_Queue::dispensed_delay,[&]{
                            return chunks.set_plant_block_world(target,Block_Types::Dynamite,0);
                        }))return false;
                        if(--stack.count<=0)stack={};
                        click(.6f);
                        return true;
                    }catch(const std::bad_alloc&){return false;}
                }
                if(t==Block_Types::Copper_Dispenser&&Portal_Ignition::is_ignition_item(stack.type)){
                    try{
                        const int durability=effective_max_durability(stack);
                        if(durability<=0||stack.damage>=durability)return true;
                        bool ignited=false;
                        if(target_type==Block_Types::Dynamite){
                            ignited=m_tnt.arm(target,m_tick.current_tick(),Tnt_Queue::dispensed_delay);
                        }else if(target_type==Block_Types::Air){
                            const auto read=[this](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z);};
                            if(const auto f=Portal_Ignition::at_opening(target,read)){
                                if(!activate_nether_frame(f->start,f->along_z))return false;
                                ignited=true;
                            }else ignited=m_fire.ignite(target,chunks);
                        }
                        if(ignited){
                            if(++stack.damage>=durability){
                                if(--stack.count<=0)stack={};else stack.damage=0;
                            }
                            click(.6f);
                        }
                        return true; // Неподходящая цель не выбрасывает и не изнашивает инструмент.
                    }catch(const std::bad_alloc&){return false;}
                }
                if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Shears){
                    if(!m_dropped_items_ptr)return false;
                    const auto result=m_mobs.shear_at_dispenser(target,stack,*m_dropped_items_ptr);
                    if(result==Mobs_Update::Shear_Result::Applied)click(.6f);
                    return result!=Mobs_Update::Shear_Result::Retry;
                }
                if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Bone_Meal){
                    const bool sapling=Sapling_Manager::is_sapling(target_type);
                    const bool applied=sapling
                        ? m_saplings_ptr&&m_saplings_ptr->fertilize(target,chunks)
                        : m_crops_ptr&&Crop_Manager::is_crop_block(target_type)&&m_crops_ptr->fertilize(target,chunks);
                    if(applied){
                        if(--stack.count<=0)stack={};
                        try{if(!sapling)invalidate_block_mesh(target.x,target.y,target.z,chunks,*m_renderer_ptr);}
                        catch(...) {} // Удобрение уже применено: визуальная работа не повторяет импульс.
                        click(.6f);
                    }
                    return true; // Неподходящая или спелая цель: порция остаётся внутри.
                }
                if(t==Block_Types::Copper_Dispenser&&
                   (stack.type==Block_Types::Sheep_Spawn_Egg||stack.type==Block_Types::Cow_Spawn_Egg||
                    stack.type==Block_Types::Pig_Spawn_Egg||stack.type==Block_Types::Chicken_Spawn_Egg||
                    stack.type==Block_Types::Zombie_Spawn_Egg||stack.type==Block_Types::Skeleton_Spawn_Egg)){
                    auto feet=target;
                    if(d.y==0&&get_block_props(target_type).is_solid)++feet.y;
                    const auto head=feet+glm::ivec3(0,1,0);
                    if(feet.y<Config::world_min_y||head.y>Config::world_max_y)return true;
                    if(!logic_world.loaded(feet.x,feet.y,feet.z)||!logic_world.loaded(head.x,head.y,head.z))return false;
                    if(get_block_props(logic_world.type(feet.x,feet.y,feet.z)).is_solid||
                       (head!=p&&get_block_props(logic_world.type(head.x,head.y,head.z)).is_solid))return true;
                    try{
                        const auto spawn=glm::vec3(feet)+glm::vec3(.5f,0.f,.5f);
                        if(!m_mobs.spawn_from_egg(stack.type,spawn,chunks))return false;
                        if(--stack.count<=0)stack={};
                        click(.6f);
                        return true;
                    }catch(const std::bad_alloc&){return false;}
                }
                if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Row_Boat){
                    try{
                        const auto launched=m_row_boats.launch(p,d,[this](glm::ivec3 q){return boat_cell(q);});
                        if(launched==Row_Boats::Launch::Waiting)return false;
                        if(launched==Row_Boats::Launch::Spawned){
                            if(--stack.count<=0)stack={};
                            click(.6f);
                            return true;
                        }
                        if(launched==Row_Boats::Launch::Blocked)return true;
                        // Без воды обычный выпуск предмета, как у пустого причала.
                    }catch(const std::bad_alloc&){return false;}
                }
                if(t==Block_Types::Copper_Dispenser&&
                   (stack.type==Block_Types::Rail_Cart||stack.type==Rail_Carts::freight_item||
                    stack.type==Rail_Carts::engine_item||stack.type==Rail_Carts::hopper_item)){
                    const auto read=[&](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z);};
                    const bool hopper=stack.type==Rail_Carts::hopper_item;
                    const auto track=Rail_Carts::dispenser_track(target,read,hopper,stack.type==Rail_Carts::freight_item);
                    if(track.waiting)return false;
                    if(track.cell){
                        try{
                            if(m_rail_carts.spawn(*track.cell,Rail_Carts::heading_for(glm::vec3(d)),
                                stack.type==Rail_Carts::freight_item,stack.type==Rail_Carts::engine_item,hopper)){
                                if(--stack.count<=0)stack={};
                                click(.6f);
                            }
                        }catch(const std::bad_alloc&){return false;}
                        return true; // Занятый путь не расходует вторую вагонетку.
                    }
                }
                if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Armor_Display){
                    const auto read=[this](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z);};
                    const auto body=[this](glm::ivec3 q){
                        return m_player_ptr&&!m_spectator&&m_player_ptr->is_alive()&&
                               m_player_ptr->intersects_block_aabb(q.x,q.y,q.z);
                    };
                    const auto room=m_armor_stands.check_placement(target,read,body);
                    if(room==Armor_Stands::Placement::Waiting)return false;
                    if(room==Armor_Stands::Placement::Ready)try{
                        if(m_armor_stands.place(target,Armor_Stands::outlet_facing(meta))){
                            if(--stack.count<=0)stack={};
                            click(.6f);
                        }
                    }catch(const std::bad_alloc&){return false;}
                    return true; // Не помещаем стойку внутрь блока или другой стойки.
                }
                if(t==Block_Types::Copper_Dispenser){
                    try{
                        if(m_player_ptr&&m_inventory_ptr&&!m_spectator&&m_player_ptr->is_alive()&&
                           get_block_props(stack.type).armor_slot!=Armor_Slot::None&&
                           m_player_ptr->intersects_block_aabb(target.x,target.y,target.z)&&
                           m_inventory_ptr->equip_armor_from(stack)){click(.6f);return true;}
                        if(m_armor_stands.equip_in_cell(target,stack)){click(.6f);return true;}
                        if(get_block_props(stack.type).armor_slot!=Armor_Slot::None&&
                           m_mobs.equip_hostile_armor_in_cell(target,stack)){click(.6f);return true;}
                    }catch(const std::bad_alloc&){return false;}
                }
                const auto prepare_ejection=[&](const Item_Stack& output,std::function<void()>& publish){
                    if(!m_dropped_items_ptr)return false;
                    const glm::vec3 dir(d);
                    const auto origin=glm::vec3(p)+glm::vec3(.5f)+dir*.72f-glm::vec3(0,.125f,0);
                    return m_dropped_items_ptr->prepare_stack_batch({&output,1},origin,
                        dir*2.f+glm::vec3(0,.2f,0),.5f,publish);
                };
                if(t==Block_Types::Copper_Dispenser&&stack.type==Block_Types::Empty_Flask&&target_type==Block_Types::Water){
                    const bool filled=Dispenser_Flask::fill(*e,selected,[&](const Item_Stack& output){
                        std::function<void()> publish;
                        if(!prepare_ejection(output,publish)||!publish)return false;
                        publish();
                        return true;
                    });
                    if(filled)click(.6f);
                    return filled;
                }
                if(t==Block_Types::Copper_Dispenser&&
                   (stack.type==Block_Types::Iron_Bucket||Liquid_Bucket::liquid(Liquid_Bucket::contents(stack.type)))){
                    const auto meta=logic_world.meta(target.x,target.y,target.z);
                    const auto plan=Liquid_Bucket::dispenser(stack.type,target_type,meta,m_world_settings.dimension=="nether");
                    if(plan){
                        const bool committed=Dispenser_Exchange::exchange(*e,selected,plan->result,prepare_ejection,[&]() noexcept {
                            if(plan->steam||(plan->cell==target_type&&Liquid_Bucket::source(target_type,meta)))return true;
                            try{return chunks.set_plant_block_world(target,plan->cell,0);}
                            catch(...){return false;}
                        });
                        if(committed)click(.6f);
                        return committed;
                    }
                }
                if(t==Block_Types::Copper_Dropper&&target_type==Block_Types::Composter){
                    if(d.y==-1&&m_crops_ptr){
                        const auto level=Farming_Rules::composter_level(chunks.get_block_meta_world(target.x,target.y,target.z));
                        const bool moved=Compost_Transfer::feed_one(stack,level,[&](Block_Types item){
                            return m_crops_ptr->use_composter(target,item,chunks)==Crop_Manager::Compost_Result::Fed;
                        });
                        if(moved)click(.6f);
                    }
                    return true; // Боковой вход или отказ компостера не выбрасывает предмет.
                }
                if(t==Block_Types::Copper_Dropper&&block_entity_type_for(target_type)!=Block_Entity_Type::None){
                    auto* dest=chunks.get_block_entity(target.x,target.y,target.z);
                    if(!dest||dest->type!=block_entity_type_for(target_type))return false;
                    bool moved=false;
                    std::optional<glm::ivec3> paired_chest;
                    if(dest->type==Block_Entity_Type::Copper_Assembler){
                        moved=Hopper::insert_assembler(stack,*dest);
                    }else if(Hopper::storage(dest->type)){
                        Block_Entity* first=dest;
                        Block_Entity* second=nullptr;
                        bool partner_unloaded=false;
                        if(shared_chest_entity(dest->type)&&dest->has_pair()){
                            const auto q=target+glm::ivec3(dest->paired_dx,0,dest->paired_dz);
                            partner_unloaded=!logic_world.loaded(q.x,q.y,q.z);
                            if(!partner_unloaded){
                                auto* pair=chunks.get_block_entity(q.x,q.y,q.z);
                                if(pair&&pair!=dest&&pair->type==dest->type&&logic_world.type(q.x,q.y,q.z)==target_type&&
                                   pair->paired_dx==-dest->paired_dx&&pair->paired_dz==-dest->paired_dz){
                                    paired_chest=q;
                                    second=pair;
                                    if(Hopper::paired_partner_first(logic_world.meta(target.x,target.y,target.z),
                                                                    logic_world.meta(q.x,q.y,q.z),dest->paired_dx,dest->paired_dz))
                                        std::swap(first,second);
                                }
                            }
                        }
                        moved=Hopper::insert_one(stack,*first,0,first->slots.size());
                        if(!moved&&second)moved=Hopper::insert_one(stack,*second,0,second->slots.size());
                        if(!moved&&partner_unloaded)return false;
                    }else if(dest->type==Block_Entity_Type::Record_Player){
                        moved=Record_Player::insert_from_inventory(stack,*dest);
                    }else if(dest->type==Block_Entity_Type::Infusion_Station){
                        using F=Hopper::Infusion_Face;
                        moved=Hopper::insert_infusion(stack,*dest,d.y<0?F::Top:(d.y>0?F::Bottom:F::Side));
                    }else if(dest->type==Block_Entity_Type::Furnace&&d.y<=0){
                        const auto& recipes=Smelting_Registry::get_instance();
                        moved=Hopper::insert_furnace(stack,*dest,d.y<0,
                            [&](Block_Types t){return recipes.get_fuel_time(t)>0.f;});
                    }
                    if(!moved)return true; // Полный контейнер не расходует предмет.
                    click(.6f);
                    Logic_Manager::Actuator_Result result{true};
                    if(dest->type==Block_Entity_Type::Furnace||dest->type==Block_Entity_Type::Infusion_Station)result.container=target;
                    if(shared_chest_entity(dest->type)){
                        result.container=target;
                        result.paired_container=paired_chest;
                    }
                    return result;
                }
                if(t==Block_Types::Copper_Dropper){
                    const auto read=[this](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z);};
                    if(auto* cargo=m_rail_carts.cargo_at(target,read)){
                        try{
                            if(Hopper::insert_one(stack,*cargo,0,cargo->slots.size())){
                                m_rail_carts.cargo_changed();
                                click(.6f);
                            }
                            return true; // Полная вагонетка: ничего не расходуется и не выпадает.
                        }catch(const std::bad_alloc&){return false;}
                    }
                }
                // Сплошной блок не отменяет действие. Свободный предмет
                // вытесняется физикой, а снаряд проверяет попадание обычным
                // путём. Только выбрасыватель пробует вставку в контейнер.
                if(!m_dropped_items_ptr)return false;
                try{
                    auto one=stack;one.count=1;
                    // Питьевое зелье остаётся целой бутылочкой. Только
                    // бросковые варианты идут через физику попаданий.
                    const bool projectile=t==Block_Types::Copper_Dispenser&&
                        (Arrow_Ammo::arrow(one.type)||one.type==Block_Types::Snowball||one.type==Block_Types::Egg||
                         (!is_drinkable(one.type)&&is_potion(one.type)));
                    if(projectile){
                        const glm::vec3 direction(d);
                        const auto origin=glm::vec3(p)+glm::vec3(.5f)+direction*.72f-glm::vec3(0,.125f,0);
                        const bool arrow=Arrow_Ammo::arrow(one.type);
                        if(!m_dropped_items_ptr->spawn_thrown(one,origin,direction*(arrow?24.f:16.f),false,arrow?4.f:1.f,true))return false;
                    }else{
                        std::function<void()> publish;
                        if(!prepare_ejection(one,publish)||!publish)return false;
                        publish();
                    }
                    if(--stack.count<=0)stack={};
                    click(.6f);
                    return true;
                }catch(const std::bad_alloc&){return false;}
            };
            m_logic.step(logic_world);
        }
        { // Spread the 25^3 discovery scan instead of stalling a single game tick.
            OC_ZONE("Tick::copper_logic discovery slice");
            if(m_logic_scan_timer==0)m_logic_scan_center=glm::ivec3(glm::floor(m_player_ptr->get_position()));
            if(m_logic_scan_timer<13){
                const int y=-12+static_cast<int>(m_logic_scan_timer)*2;
                logic_world.observe_cauldron=[this](glm::ivec3 p){m_rain_cauldron_index.track(p,true);};
                m_logic.discover_slice(logic_world,m_logic_scan_center,12,y,std::min(y+1,12));
            }
            m_logic_scan_timer=(m_logic_scan_timer+1)%20;
        }
        for (const glm::ivec3& pos : m_logic.take_changed()) {
            const auto audio_delta=glm::vec3(pos)-tick_player_eye();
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
        m_tick.events().emit_batch(m_logic.take_triggered(),
            [](const glm::ivec3& pos){return Copper_Triggered{pos};});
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
            const bool concrete=static_cast<Block_ID>(top.type)>=Color_Workshop::concrete_first&&
                static_cast<Block_ID>(top.type)<Color_Workshop::concrete_first+Color_Workshop::colors;
            const auto displaced=concrete&&bottom.type==Block_Types::Water?Falling_Blocks::Cell{}:bottom;
            if(!m_chunk_manager_ptr->set_block_world(from.x,from.y,from.z,displaced.type,displaced.meta)){
                m_chunk_manager_ptr->set_block_world(to.x,to.y,to.z,bottom.type,bottom.meta);
                return false;
            }
            return true;
        };
        m_falling_blocks.tick(around,read,move,[this](glm::ivec3 p,Block_Types hardened){
            return m_chunk_manager_ptr->set_block_world(p.x,p.y,p.z,hardened,0);
        },[&](glm::ivec3 p,Falling_Blocks::Cell banner){
            auto support=read(p+Banner_Rules::support(banner.meta));
            if(!support)return false; // an unstreamed support is not air
            const auto& props=get_block_props(support->type);
            if(props.is_solid&&props.shape==Block_Shape::None)return false;
            std::function<void()> publish;
            if(!m_dropped_items_ptr->prepare_mob_drop(glm::vec3(p)+glm::vec3(.5f),Item_Stack{banner.type,1},publish)
                ||!m_chunk_manager_ptr->set_plant_block_world(p,Block_Types::Air,0))return false;
            publish();return true;
        },[this](glm::ivec3 p,Falling_Blocks::Cell support){
            if(!m_logic.has_echo_sensors()||Echo_Sensor::wool(support.type))return;
            try{
                const auto world=make_chunk_world(*m_chunk_manager_ptr);
                m_logic.notify_landing_vibration(world,glm::vec3(p)+glm::vec3(.5f));
            }catch(const std::bad_alloc&){} // эхо не отменяет падение блока
        });
    });
    m_tick.add("item_frame_support",Phase::Simulate,37,[this](float){tick_item_frame_support();});
    m_tick.add("tnt", Phase::Simulate, 38, [this](float) {
        OC_ZONE("Tick::tnt");
        m_tnt.step(m_tick.current_tick(),[this](glm::ivec3 p){
            if(p.y<Config::world_min_y||p.y>Config::world_max_y)return Tnt_Queue::State::Gone;
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(p.x,p.y,p.z);
            const auto* chunk=m_chunk_manager_ptr->get_chunk(c.x,c.y,c.z);
            if(!chunk)return Tnt_Queue::State::Missing;
            const auto l=p-c*glm::ivec3(Config::chunk_size,Config::chunk_height,Config::chunk_size);
            return chunk->get_block(l.x,l.y,l.z)==Block_Types::Dynamite?Tnt_Queue::State::Ready:Tnt_Queue::State::Gone;
        },[this](glm::ivec3 p){return detonate(p,4.f);},[this](glm::ivec3 p){
            // Primed TNT falls under gravity, but never loads/generates a chunk.
            // It stays an ordinary block until its fuse reaches zero.
            if((m_tick.current_tick()&1u)!=0u||p.y<=Config::world_min_y)return p;
            const glm::ivec3 below=p-glm::ivec3(0,1,0);
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(below.x,below.y,below.z);
            if(!m_chunk_manager_ptr->get_chunk(c.x,c.y,c.z))return p;
            if(m_chunk_manager_ptr->get_block_world(below.x,below.y,below.z)!=Block_Types::Air||m_tnt.contains(below))return p;
            const uint8_t meta=m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z);
            try {
                m_falling_blocks.notify(p);
                if(!m_chunk_manager_ptr->set_blast_blocks_world({{below,Block_Types::Dynamite},{p,Block_Types::Air}},{meta,0}))return p;
            }catch(const std::bad_alloc&){return p;}
            return below;
        });
    });
    m_tick.add("dropped_items", Phase::Simulate, 40, [this](float dt) {
        OC_ZONE("Tick::dropped_items");
        // Подбирать предметы можно только в Survival и пока жив.
        const glm::vec3 player_pos = m_player_ptr->get_position();
        if (!m_inventory_panel_open && !is_container_open())
            m_inventory_ptr->drop_carried_into_inventory();
        const int xp_before=m_inventory_ptr->xp_level();bool aimed_projectile=false;
        m_dropped_items_ptr->update(
            dt,
            *m_chunk_manager_ptr,
            player_pos,
            m_player_ptr->get_height(),
            (!m_spectator && m_player_ptr->is_alive()) ? m_inventory_ptr.get() : nullptr,
            [this,&aimed_projectile](glm::vec3 start,glm::vec3 dir,float reach,bool guardian) {if(guardian)return m_mobs.trace_guardian_shot(start,dir,reach);aimed_projectile=true;const float mob=m_mobs.aim(start,dir,reach),v=m_world_settings.dimension=="overworld"?m_villages.aim(start,dir,reach):-1.f;return mob<0.f?v:v<0.f?mob:std::min(mob,v);});

        if(m_dropped_items_ptr->take_xp_sound())m_audio.play(m_inventory_ptr->xp_level()>xp_before?Audio::Sound::LevelUp:Audio::Sound::Experience,glm::vec3(0),.65f,3,true);
        if(m_dropped_items_ptr->take_pickup_sound())m_audio.play(Audio::Sound::Pickup,glm::vec3(0),.58f,2,true);
        // Разбившиеся шарики: эффект получают мобы и игрок в радиусе разлёта.
        m_tick.events().emit_batch(m_dropped_items_ptr->take_thrown_hits());
        if(aimed_projectile){m_mobs.aim(tick_player_eye(),tick_look_front());if(m_world_settings.dimension=="overworld")m_villages.aim(tick_player_eye(),tick_look_front(),Config::player_attack_reach);}
    });
}

Mob_Player_View Game::mob_view() const {
    Mob_Player_View view;
    const bool vulkan=simulation_owns_view()?m_simulation_step_view.vulkan:is_vulkan_renderer();
    view.spawn_radius = static_cast<float>(Visual_Render_Distance::interactive(m_render_distance,vulkan) * Config::chunk_size) * 2.0f / 3.0f;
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
    view.forward = simulation_owns_view() ? Game_Frame_View::vector3(m_simulation_step_view.look.front) : m_camera_ptr->get_front();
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
    if (result.cancel_block_actions) m_block_interaction_ptr->cancel_actions();
    if(result.hostile_explosion)detonate(*result.hostile_explosion,3.f);
    if(m_game_mode==Game_Mode::Survival&&!m_spectator&&m_dropped_items_ptr)for(const auto& shot:result.witch_throws)m_dropped_items_ptr->spawn_thrown(Item_Stack{shot.type,1},shot.origin,shot.velocity,true);
    if (result.set_player_position) {
        m_player_ptr->set_position(result.player_position);
        if (!simulation_owns_view()) m_camera_ptr->set_position(result.player_position + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f));
    }
    if(m_carrier_cargo && (!m_mobs.riding_slime()||!m_mobs.ridden_cargo()))close_container();
    if (result.set_riding) {m_player_ptr->set_riding(result.riding);m_audio.play(Audio::Sound::Cloth,glm::vec3(0),.55f,2,true);}
    if (result.damage_held_tool && m_inventory_ptr->damage_selected_tool(1))m_audio.play(Audio::Sound::ToolBreak,{},.8f,3,true);
    for(unsigned i=0;i<result.audio_count;++i){const auto& cue=result.audio[i];m_audio.play(cue.sound,cue.position,cue.gain,cue.priority);}
    if (result.exhaustion > 0.0f) m_player_ptr->add_exhaustion(result.exhaustion);
    if(result.jellyfish_hits.size()==1)m_tick.events().emit(Jellyfish_Sting{result.jellyfish_hits.front()});
    else if(!result.jellyfish_hits.empty())m_tick.events().emit_batch(result.jellyfish_hits,
        [](int damage){return Jellyfish_Sting{damage};});
    // Creative/spectator still show boss behaviour, but don't enqueue attacks
    // that cannot damage the player. Check again at delivery (mode can change).
    if(m_game_mode == Game_Mode::Survival && !m_spectator && m_player_ptr->is_alive()){
        const auto feet=m_player_ptr->get_position();
        const auto event=[feet](const Mob_Result::Player_Hit& hit){
            return Combat_Damage{hit.damage,hit.source?std::optional<glm::vec3>(*hit.source-feet):std::nullopt};
        };
        if(result.player_hits.size()==1)m_tick.events().emit(event(result.player_hits.front()));
        else if(!result.player_hits.empty())m_tick.events().emit_batch(result.player_hits,event);
        else if(result.player_damage>0)m_tick.events().emit(Combat_Damage{result.player_damage,{}});
    }
}

void Game::apply_combat_damage(int raw_damage,std::optional<glm::vec3> toward_attacker,std::optional<Potion_Info> projectile_effect) {
    if (raw_damage <= 0 || m_game_mode != Game_Mode::Survival || m_spectator || !m_player_ptr->is_alive()) return;
    if(toward_attacker&&m_shield_guard.blocks(tick_look_front(),*toward_attacker)){
        const bool off=m_shield_guard.hand()==Shield_Guard::Hand::Off;
        const auto guard_item=off?m_inventory_ptr->offhand().type:m_inventory_ptr->get_selected_block();
        if(guard_item==Block_Types::Banded_Shield){
            const int wear=Shield_Guard::wear(raw_damage);
            const bool broken=wear>0&&(off?m_inventory_ptr->damage_offhand(wear):m_inventory_ptr->damage_selected_tool(wear));
            if(broken)m_shield_guard.reset();
            award_advancement(Advancements::Id::Guard);
            m_audio.play(broken?Audio::Sound::ToolBreak:Audio::Sound::Metal,{},.75f,4,true);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Shield] Blocked "+std::to_string(raw_damage)+(off?" offhand":" main hand"));
            return;
        }
    }
    if(toward_attacker&&m_shield_guard.active()&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Shield] Rear or side hit");
    const int points = std::min(m_inventory_ptr->armor_points(), Config::armor_points_cap);
    const float reduction = static_cast<float>(points) / Config::armor_points_divisor;
    const float extra = std::min(0.80f, 0.04f*m_inventory_ptr->total_enchant_protection());
    const int damage = static_cast<int>(std::ceil(static_cast<float>(raw_damage)*(1.0f-reduction)*(1.0f-extra)));
    const int hp=m_player_ptr->get_health();
    const auto absorption=m_player_ptr->absorption_health();
    m_player_ptr->take_damage(std::max(damage,1));
    if(projectile_effect&&m_player_ptr->is_alive()&&
       (m_player_ptr->get_health()<hp||m_player_ptr->absorption_health()<absorption))try{
        const auto& p=*projectile_effect;m_player_ptr->effects().apply(p.effect,p.duration,p.amplifier);
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Tipped Arrow] Effect applied to player");
    }catch(const std::bad_alloc&){}
    m_audio.play(Audio::Sound::Hurt,glm::vec3(0),.85f,4,true);
    m_inventory_ptr->damage_armor(1);
}

Player_Visual_Pose Game::current_player_pose() const {
    return {m_player_ptr->get_position(), m_player_ptr->get_eye_height()};
}

Player_Visual_Pose Game::visual_player_pose() const {
    return m_previous_player_pose.interpolate(current_player_pose(), m_tick.alpha());
}

void Game::publish_world_frame(const Gameplay_Step_View& view) {
    if (!m_chunk_manager_ptr || !m_player_ptr) return;
    const uint64_t epoch = m_chunk_manager_ptr->vulkan_resident_epoch();
    const uint64_t tick = m_tick.total_ticks();
    if (!view.vulkan) {
        // Capture immutable resident meshes, including those behind the last
        // simulation view. The old frustum is only a streaming/LOD priority hint;
        // the graphics owner can turn the camera without waiting for another tick.
        const auto frame = m_frame_view.acquire();
        if (!frame || view.width <= 0 || view.height <= 0) return;
        const auto eye = Player_Visual_Pose{frame->vector3(frame->visual_feet),frame->visual_eye_height}.eye();
        const float aspect = float(view.width) / float(view.height);
        const Frustum frustum(frame->projection_matrix(aspect) * frame->view_matrix(eye));
        auto residents = std::make_shared<const std::vector<Renderable_Chunk>>(
            m_chunk_manager_ptr->get_renderable_chunks(&frustum, &eye, m_flora_distance, frame->player.spectator, true));
        m_world_frame.publish(tick, epoch, std::move(residents), {}, m_renderer_ptr->chunk_cache_revision(),0,m_world_identity);
        return;
    }
    const auto feed_revision=m_vulkan_feed_lifecycle.revision();
    const auto previous_world_frame=m_world_frame.acquire();
    // Render may run at thousands of FPS: the light probe is tick-driven,
    // except when a chunk arrives while the simulation is paused.
    if (m_world_frame_last_tick == tick && m_world_resident_epoch == epoch &&
        previous_world_frame && previous_world_frame->vk_feed_revision == feed_revision &&
        m_world_resident_shared &&
        m_prepared_selection_capacity==m_prepared_capacity.load(std::memory_order_acquire) &&
        m_prepared_last_dirty == Chunk::dirty_event_count() &&
        m_prepared_last_interactive == Chunk::interactive_event_count()) {
        if (!m_prepared_chunk_pending ||
            std::chrono::steady_clock::now()-m_prepared_last_capture_time<
                std::chrono::milliseconds(50)) return;
    }
    if (epoch != m_world_resident_epoch || !m_world_resident_shared) {
        const auto& source = m_chunk_manager_ptr->get_vulkan_resident_chunks();
        auto values = std::make_shared<std::vector<Renderable_Chunk>>();
        values->reserve(source.size());
        for (const auto& chunk : source) {
            auto value = chunk;
            // Vulkan membership does not need the OpenGL payload.
            value.meshes = nullptr;
            values->push_back(value);
        }
        m_world_resident_shared = std::move(values);
        m_world_resident_epoch = epoch;
    }
    // The light probe uses the logical eye of the same world update. The render
    // may display this for multiple frames without reading Chunk_Manager.
    auto lights = m_chunk_manager_ptr->collect_visual_block_lights(
        current_player_pose().eye(), 16);
    m_world_frame.publish(tick, epoch, m_world_resident_shared, std::move(lights), 0, feed_revision,m_world_identity);
    m_world_frame_last_tick = tick;
    publish_vulkan_chunk_sources(epoch,tick,feed_revision);
}

void Game::publish_vulkan_chunk_sources(uint64_t chunkEpoch,uint64_t tick,uint64_t feedRevision) {
    using namespace OptiCraft::Vulkan;
    if(!m_world_resident_shared || !m_chunk_manager_ptr || !m_world_generator)return;
    const int32_t dimension=static_cast<int32_t>(m_world_generator->get_dimension_id());
    // Authoritative reads and packing happen only on the simulation/world
    // owner, never from Game::render_gameplay(). Captures are bounded per tick.
    const glm::vec3 eye=current_player_pose().eye();
    const std::array<int32_t,3> center{
        int32_t(std::floor(double(eye.x)/Config::chunk_size)),
        int32_t(std::floor(double(eye.y)/Config::chunk_height)),
        int32_t(std::floor(double(eye.z)/Config::chunk_size))};
    const auto now=std::chrono::steady_clock::now();
    const uint64_t dirty=Chunk::dirty_event_count();
    const size_t captureCapacity=m_prepared_capacity.load(std::memory_order_acquire);
    const bool rescan=m_prepared_selection_epoch!=chunkEpoch ||
        m_prepared_selection_capacity!=captureCapacity ||
        m_prepared_selection_dimension!=dimension ||m_prepared_selection_center!=center ||
        (m_prepared_selection_dirty!=dirty &&
         now-m_prepared_last_selection_time>=std::chrono::milliseconds(100));
    if(rescan) {
        std::vector<ChunkKey> keys;
        keys.reserve(m_world_resident_shared->size());
        std::unordered_set<ChunkKey,ChunkKeyHash> solid;
        solid.reserve(m_world_resident_shared->size());
        for(const auto& member:*m_world_resident_shared){
            const auto p=member.position;
            const auto* c=m_chunk_manager_ptr->get_chunk(p.x,p.y,p.z);
            if(!c)continue;
            const ChunkKey key{dimension,p.x,p.y,p.z};
            keys.push_back(key);
            if(c->has_blocks())solid.insert(key);
        }
        std::erase_if(keys,[&](const ChunkKey& k){return !solid.contains(k) && !needsAirHalo(k,solid);});
        const auto nearer=[&](const ChunkKey& a,const ChunkKey& b){
            const auto dist=[&](const ChunkKey& p){
                const double x=double(p.x)-center[0],y=double(p.y)-center[1],z=double(p.z)-center[2];
                return x*x+y*y+z*z;
            };
            const auto da=dist(a), db=dist(b);
            if(da!=db)return da<db;
            if(a.x!=b.x)return a.x<b.x;
            if(a.y!=b.y)return a.y<b.y;
            return a.z<b.z;
        };
        // Match the actual graphics slot budget. A second smaller hard cap
        // silently removes visible CPU chunks (including terrain columns).
        // Per-update packing remains independently bounded below.
        if(keys.size()>captureCapacity){
            std::nth_element(keys.begin(),keys.begin()+captureCapacity,keys.end(),nearer);
            keys.resize(captureCapacity);
        }
        std::sort(keys.begin(),keys.end(),nearer);
        m_prepared_selected_keys=std::move(keys);
        m_prepared_selection_center=center;
        m_prepared_selection_epoch=chunkEpoch;
        m_prepared_selection_capacity=captureCapacity;
        m_prepared_selection_dimension=dimension;
        m_prepared_selection_dirty=dirty;
        m_prepared_last_selection_time=now;
    }
    const auto& keys=m_prepared_selected_keys;
    const auto probe=[&](const ChunkKey& k)->std::optional<PreparedChunkRevision>{
        const auto* c=m_chunk_manager_ptr->get_chunk(k.x,k.y,k.z);
        if(!c)return std::nullopt;
        return PreparedChunkRevision{c->get_instance_id(),c->get_blocks_version(),
                                     c->get_dirty_epoch(),c->interactive_mesh_epoch()};
    };
    static const bool compactCapture=[]{
        const char* flag=std::getenv("OPTICRAFT_VULKAN_COMPACT_CAPTURE");
        return !flag || std::string_view(flag)!="0";
    }();
    const auto capture=[&](const ChunkKey& k,const PreparedChunkRevision& expected)
        ->std::shared_ptr<const PreparedChunk>{
        const auto* c=m_chunk_manager_ptr->get_chunk(k.x,k.y,k.z);
        if(!c || !probe(k) || *probe(k)!=expected)return {};
        auto result=std::make_shared<PreparedChunk>();
        result->key=k;
        result->instance=expected.instance;
        result->blocksVersion=expected.blocks;
        result->meshVersion=expected.mesh;
        result->interactiveEpoch=expected.interactive;
        result->containsBlocks=c->has_blocks();
        const auto& grid=c->get_blocks();
        result->blocksUniform=grid.is_uniform();
        result->paletteIds=grid.palette();
        result->overlayReference=c->overlay_reference();
        if(result->blocksUniform){
            const auto id=uint32_t(static_cast<uint16_t>(grid.uniform_block()));
            result->blockWords={id|(id<<16u)};
        }else if(compactCapture && grid.palette_index_bits()<16){
            result->blockPaletteBits=grid.palette_index_bits();
            grid.copy_palette_words(result->blockPaletteWords);
        }else{
            std::array<uint16_t,kChunkVoxels> blocks{};
            grid.unpack(blocks.data());
            result->blockWords.resize(kChunkBlockWords);
            packBlockIds(blocks,result->blockWords);
        }
        const auto& entries=grid.packed_meta_entries();
        if(compactCapture&&!entries.empty()){
            const auto present=[](uint32_t entry){return Chunk_MetaWord::value(entry)!=0;};
            const size_t count=std::count_if(entries.begin(),entries.end(),present);
            if(count==0)result->metaWords={0u};
            else if(count<kChunkVoxels/4){
                // Capture owns its copy. GPU upload retains its dense/uniform ABI.
                if(count==entries.size())result->packedSparseMeta=entries;
                else{
                    result->packedSparseMeta.reserve(count);
                    std::copy_if(entries.begin(),entries.end(),
                                 std::back_inserter(result->packedSparseMeta),present);
                }
            }else result->metaWords=packChunkMetadataWords(entries);
        }else result->metaWords=packChunkMetadataWords(entries);
        const auto& light=c->get_light_grid();
        result->lightUniform=light.is_uniform();
        light.pack_capture_words(result->lightWords);
        if(probe(k)!=std::optional<PreparedChunkRevision>{expected})return {};
        return result;
    };
    // Interactive edits take precedence over streaming. The normal budget is
    // 16 captures/tick (not 16 uploads per Vulkan present). When edits are
    // pending allow 32, still bounding worst-case synchronous CPU work.
    const size_t budget=m_prepared_last_interactive!=UINT64_MAX &&
        Chunk::interactive_event_count()!=m_prepared_last_interactive?32u:16u;
    m_prepared_chunk_cache.update(keys,probe,capture,budget);
    m_prepared_last_capture_time=std::chrono::steady_clock::now();
    // Continue bounded population even if the game is paused and no revision
    // changed. Otherwise the initial 16 sources would remain the only ones.
    m_prepared_chunk_pending=m_prepared_chunk_cache.pending()>0;
    PreparedChunkFrame frame;
    frame.dimension=dimension;
    frame.simulationTick=tick;
    frame.world_identity=m_world_identity;
    frame.chunkSetEpoch=chunkEpoch;
    frame.feedRevision=feedRevision;
    frame.dirtyEpoch=Chunk::dirty_event_count();
    frame.interactiveEpoch=Chunk::interactive_event_count();
    frame.captureEpoch=m_prepared_chunk_cache.revision();
    frame.selectionCapacity=m_prepared_selection_capacity;
    frame.pending=m_prepared_chunk_cache.pending();
    frame.chunks=m_prepared_chunk_cache.snapshot();
    if(std::getenv("OPTICRAFT_FRAME_CSV"))
        for(const auto& [_,chunk]:frame.chunks){
            const auto bytes=chunk->payloadBytes();
            for(size_t i=0;i<bytes.size();++i)frame.payloadBytes[i]+=bytes[i];
        }
    m_prepared_chunk_exchange.publish(std::move(frame));
    m_prepared_last_dirty=Chunk::dirty_event_count();
    m_prepared_last_interactive=Chunk::interactive_event_count();
}

void Game::publish_frame_view() {
    if (!m_camera_ptr || !m_window_ptr) { m_render_frame.invalidate(); m_frame_view.invalidate(); return; }
    const auto view=Gameplay_Step_View::capture(*m_camera_ptr,*m_window_ptr);
    publish_frame_view(view);
    commit_render_frame(view.vulkan);
}

void Game::publish_frame_view(const Gameplay_Step_View& view,
                              std::optional<Game_Frame_View::Clock::time_point> step_time) {
    if (!m_player_ptr || !m_inventory_ptr) { m_frontend_panels.publish({}); m_frame_view.invalidate(); return; }
    validate_world_container();
    const auto visual = visual_player_pose();
    const auto logical_pose = current_player_pose();
    const auto logical = logical_pose.eye();
    const auto front = Game_Frame_View::vector3(view.look.front);
    Game_Frame_View frame;
    frame.visual_feet = {visual.feet.x, visual.feet.y, visual.feet.z};
    frame.visual_eye_height = visual.eye_height;
    frame.logical_eye_height = logical_pose.eye_height;
    // Tie the sampled tick phase to the start of the owner step, not the end
    // of potentially expensive snapshot preparation. Lifecycle/paused frames
    // intentionally have no running interpolation clock.
    if (step_time && m_tick.speed() > 0.0f) {
        frame.visual_sample_time = *step_time;
        frame.visual_remaining_seconds = (1.0 - m_tick.alpha()) * Tick::STEP / m_tick.speed();
    }
    frame.logical_eye = {logical.x, logical.y, logical.z};
    frame.logical_feet = {logical_pose.feet.x, logical_pose.feet.y, logical_pose.feet.z};
    auto& status = frame.player;
    status.alive = m_player_ptr->is_alive();
    const auto& effects = m_player_ptr->effects();
    status.invisible = effects.has(Status_Effect::Invisibility);
    status.flying = m_player_ptr->is_flying();
    status.gliding = m_player_ptr->is_gliding();
    status.survival = m_game_mode == Game_Mode::Survival;
    status.spectator = m_spectator;
    status.health = m_player_ptr->get_health();
    status.max_health = m_player_ptr->get_max_health();
    status.absorption = m_player_ptr->absorption_health();
    status.pumpkin_mask=m_inventory_ptr->get_armor_slot(0).type==Block_Types::Carved_Pumpkin;
    status.food = m_player_ptr->get_food_level();
    status.max_food = m_player_ptr->get_max_food();
    status.air = m_player_ptr->get_air();
    status.max_air = m_player_ptr->get_max_air();
    status.night_vision_floor = effects.night_vision_floor();
    status.capture_effects(effects.slots());
    status.xp_level = m_inventory_ptr->xp_level();
    status.xp_progress = m_inventory_ptr->xp_progress();
    status.selected_block = static_cast<std::uint16_t>(m_inventory_ptr->get_selected_block());
    status.selected_index = m_inventory_ptr->get_selected_index();
    status.use_slot = m_use_slot;
    status.use_item = static_cast<std::uint16_t>(m_use_item);
    status.bow_charge = m_bow_charge;
    status.drink_progress = m_drink_progress/(m_use_item==Block_Types::Milk_Bucket?Milk_Use::seconds:.8f);
    frame.front = view.look.front;
    frame.up = view.look.up;
    frame.right = view.look.right;
    frame.fov = view.fov;
    frame.near_clip = view.near_clip;
    frame.far_clip = view.far_clip;
    static_assert(Inventory::k_hotbar_size == std::tuple_size_v<decltype(frame.hotbar)>);
    frame.minimap_allowed = m_minimap.required_item < 0;
    frame.offhand=make_hud_slot(m_inventory_ptr->offhand());
    frame.guard_progress=m_shield_guard.progress();
    frame.guard_offhand=m_shield_guard.hand()==Shield_Guard::Hand::Off;
    if(!frame.offhand.empty&&int(m_inventory_ptr->offhand().type)==m_minimap.required_item)
        frame.minimap_allowed=true;
    for (size_t i=0; i<frame.hotbar.size(); ++i) {
        const auto slot = m_inventory_ptr->get_hotbar_slot(i);
        frame.hotbar[i] = make_hud_slot(slot);
        if (slot.type!=Block_Types::Air && int(slot.type)==m_minimap.required_item &&
            (m_game_mode==Game_Mode::Creative || !slot.is_empty())) frame.minimap_allowed=true;
    }
    // Compose on the world owner; render consumes only owned presentation values.
    if (m_minimap.panel!=Minimap::Panel::None ||
        (m_tick_player_actions && m_minimap.enabled && frame.minimap_allowed)) {
        const auto entity_frame = m_entity_frame.acquire();
        static const std::vector<Minimap::Marker> empty_markers;
        frame.minimap_panel_generation=m_ui_actions.ticket().generation;
        frame.minimap=m_minimap.capture_presentation(visual.feet,front,
            entity_frame ? entity_frame->markers : empty_markers,
            frame.minimap_allowed,m_tick_player_actions);
    }
    if(m_survey_open&&m_tick_player_actions&&m_minimap.panel==Minimap::Panel::None){
        const auto slot=m_inventory_ptr->get_hotbar_slot(size_t(m_inventory_ptr->get_selected_index()));
        if(slot.type==k_filled_survey_map&&slot.survey_id==m_survey_open){
            if(const auto* m=m_survey_maps.find(slot.survey_id)){
                auto present=std::make_shared<Minimap::Presentation>();
                auto& map=present->map.emplace();
                static_assert(Survey_Map::side==Minimap::cells);
                map.pixels=m->colors;
                for(auto& col:map.pixels)if(!col)col=0xc5a16a;
                map.caption=tr("survey.title")+" #"+std::to_string(m->id);
                map.coordinates=std::to_string(m->origin_x*Survey_Map::world_step)+", "+std::to_string(m->origin_z*Survey_Map::world_step);
                map.enlarged=map.center_large=true;
                map.cursor_delta.reset();
                const glm::vec2 cell=glm::vec2(logical.x,logical.z)/float(Survey_Map::world_step);
                if(m_world_generator&&m->dimension==unsigned(m_world_generator->get_dimension_id())&&
                   m->contains(int(std::floor(cell.x)),int(std::floor(cell.y)))){
                    map.cursor_delta=cell-glm::vec2(m->origin_x,m->origin_z)-float(Survey_Map::side)*.5f;
                    const glm::vec2 f(front.x,front.z);
                    if(glm::length(f)>.001f)map.direction=glm::normalize(f);
                }
                frame.minimap=std::move(present);
            }
        }
    }
    auto& env = frame.environment;
    env.overworld = m_world_settings.dimension == "overworld";
    env.nether = m_world_settings.dimension == "nether";
    env.end = m_world_settings.dimension == "end";
    env.dimension_id = m_world_generator ? static_cast<int>(m_world_generator->get_dimension_id()) : 0;
    env.sky_color = m_weather.apply_to_sky(m_day_night_cycle.get_sky_color());
    if (env.nether) {
        constexpr std::array<glm::vec3,5> fog={
            glm::vec3(0.115f,0.033f,0.034f), glm::vec3(0.135f,0.025f,0.050f),
            glm::vec3(0.027f,0.102f,0.122f), glm::vec3(0.060f,0.068f,0.091f),
            glm::vec3(0.072f,0.068f,0.080f)};
        const int biome=m_world_generator ? m_world_generator->get_nether_biome(int(logical.x),int(logical.z)) : 0;
        env.sky_color=fog[size_t(std::clamp(biome,0,4))];
    } else if (env.end) env.sky_color=glm::vec3(0.044f,0.033f,0.082f);
    env.ambient=scene_ambient();
    env.daylight=m_day_night_cycle.get_sky_brightness();
    env.sun_direction=m_day_night_cycle.get_sun_direction();
    env.moon_direction=m_day_night_cycle.get_moon_direction();
    env.sun_darkness=m_day_night_cycle.get_sun_darkness();
    env.moon_darkness=m_day_night_cycle.get_moon_darkness();
    env.moon_illumination=m_day_night_cycle.get_moon_illumination();
    env.time=m_day_night_cycle.get_normalized_time();
    env.visual_distance=get_effective_visual_distance();
    env.cpu_radius=Visual_Render_Distance::interactive(env.visual_distance,view.vulkan);
    switch(m_weather.get_weather()) {
        case Weather::Clear: env.cloudiness=.18f; break;
        case Weather::Cloudy: env.cloudiness=.62f; break;
        case Weather::Rain: env.cloudiness=.85f; break;
    }
    if (m_block_interaction_ptr) {
        auto& target=frame.target;
        target.hit=m_block_interaction_ptr->get_current_hit();
        target.eat_progress=m_block_interaction_ptr->get_eat_progress();
        target.break_progress=m_block_interaction_ptr->get_break_progress();
        const auto& hit=target.hit;
        if(m_chunk_manager_ptr && hit.hit && Logic_Manager::is_wire(hit.block_type)) {
            const glm::ivec3 p{hit.block_x,hit.block_y,hit.block_z};
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(p.x,p.y,p.z);
            if(m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z)&&
               Logic_Manager::is_wire(m_chunk_manager_ptr->get_block_world(p.x,p.y,p.z)))
                target.copper_signal=m_logic.wire_signal(p);
        }
    }
    if constexpr (Player_Model::enabled) {
        const auto light_cell=glm::ivec3(glm::floor(visual.feet+glm::vec3(0,.65f,0)));
        const int packed=m_chunk_manager_ptr?
            int(m_chunk_manager_ptr->get_packed_light_world(light_cell.x,light_cell.y,light_cell.z)):-1;
        frame.player_model=m_player_model.capture_frame(visual.feet,glm::degrees(std::atan2(front.x,front.z)),view.vulkan,packed);
    }
    capture_crypt_tracker(frame,logical_pose.feet);
    if(m_chunk_manager_ptr){
        frame.active_beacons=m_beacon_views;
        frame.torch_flames=m_chunk_manager_ptr->collect_torch_flames(logical_pose.eye());
        frame.item_frames.reserve(m_item_frames.frames().size());
        for(const auto& f:m_item_frames.frames()){
            const auto center=f.center();const auto d=center-logical;
            if(glm::dot(d,d)>112.f*112.f)continue;
            const auto p=f.cell();
            if(!inspect_block_at(p.x,p.y,p.z))continue;
            const auto light=m_chunk_manager_ptr->get_packed_light_world(p.x,p.y,p.z);
            frame.item_frames.push_back({center,glm::vec3(Item_Frames::normals[f.side]),
                f.item.is_empty()?Block_Types::Air:f.item.type,f.angle,float(light)});
        }
        frame.armor_stands.reserve(m_armor_stands.stands().size());
        for(const auto& s:m_armor_stands.stands()){
            const auto p=s.base();
            const auto d=p-logical;if(glm::dot(d,d)>128.f*128.f)continue;
            const auto q=s.cell+glm::ivec3(0,1,0);
            if(!inspect_block_at(q.x,q.y,q.z))continue;
            Armor_Stand_Visual v{p,Armor_Stands::directions[s.facing],
                float(m_chunk_manager_ptr->get_packed_light_world(q.x,q.y,q.z)),{}};
            for(unsigned i=0;i<4;++i)v.gear[i]=s.gear[i].is_empty()?Block_Types::Air:s.gear[i].type;
            frame.armor_stands.push_back(v);
        }
        m_mobs.append_leads(logical, Game_Frame_View::vector3(view.look.front), *m_chunk_manager_ptr, frame.leads);
        frame.row_boats.reserve(m_row_boats.boats().size());
        for(const auto& b:m_row_boats.boats()){
            const auto p=b.position;
            if(glm::distance(p,logical)>150.f)continue;
            const glm::ivec3 q(glm::floor(p+glm::vec3(0,.5f,0)));
            if(!inspect_block_at(q.x,q.y,q.z))continue;
            const auto light=m_chunk_manager_ptr->get_packed_light_world(q.x,q.y,q.z);
            frame.row_boats.push_back({p,b.forward(),float(light),b.previous,b.heading,b.previous_heading});
        }
        m_sign_text.nearby(glm::ivec3(glm::floor(logical)),22,[&](glm::ivec3 p,const Sign_Text::Lines& lines){
            const auto block=inspect_block_at(p.x,p.y,p.z);
            if(!block)return false;
            const auto shape=get_block_props(*block).shape;
            if(shape!=Block_Shape::Sign&&shape!=Block_Shape::HangingSign)return false;
            const uint8_t meta=m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z);
            const auto b=m_chunk_manager_ptr->get_packed_light_world(p.x,p.y,p.z);
            frame.sign_text.push_back({p,lines,meta,shape==Block_Shape::HangingSign,float(b)});
            return true;
        });
        frame.rail_carts.reserve(m_rail_carts.carts().size());
        for(const auto& c:m_rail_carts.carts()){
            const auto p=c.position();
            if(glm::distance(p,logical)>160.f)continue;
            const glm::ivec3 q(glm::floor(p+glm::vec3(0,.5f,0)));
            if(!inspect_block_at(q.x,q.y,q.z))continue;
            const auto light=m_chunk_manager_ptr->get_packed_light_world(q.x,q.y,q.z);
            frame.rail_carts.push_back({p,c.direction(),static_cast<float>(light),c.previous,0.f,0.f,static_cast<bool>(c.cargo),c.engine,c.fuel_ticks>0,c.hopper});
        }
    }
    if(m_fishing_line&&m_chunk_manager_ptr){
        const auto delta=m_fishing_line->position-logical;
        const float distance=glm::length(delta);
        if(distance>.02f&&distance<=Fishing_Line::max_range){
            const auto hit=Raycast::cast(logical,delta/distance,distance,*m_chunk_manager_ptr);
            if(!hit.hit||hit.distance>=distance-.1f){
                const float bite=m_fishing_line->phase==Fishing_Line::Phase::Bite
                    ? float(m_fishing_line->timer)/Fishing_Line::bite_ticks:0.f;
                frame.fishing=Game_Frame_View::Fish_Visual{m_fishing_line->position,bite,m_fishing_line->offhand()};
            }
        }
    }
    if(m_crypt_menu){
        frame.crypt_menu=std::make_shared<const Crypt_Menu>(make_crypt_menu());
        frame.crypt_menu_generation=m_ui_actions.ticket().generation;
    }
    frame.chunks_loaded=m_chunk_manager_ptr?m_chunk_manager_ptr->get_loaded_count():0;
    // Preserve the command-file readiness check without a frontend traversal
    // of live chunks. The extra 27 probes are restricted to debug sessions.
    if (std::getenv("OPTICRAFT_CMDFILE")) frame.command_world_ready=get_world_load_progress()>=1.0f;
    auto chat=m_chat_presentation.capture();
    const bool chat_visible=chat.has_value();
    if(m_inventory_panel_open || is_container_open() || chat_visible || m_show_debug_hud) {
        auto ui=std::make_shared<Game_Ui_Frame>();
        if(chat_visible) ui->chat=std::move(*chat);
        if(is_container_open() || m_inventory_panel_open) {
            auto& panel=ui->panel.emplace();
            panel.generation=m_ui_actions.ticket().generation;
            panel.inventory_dragging=m_inventory_drag_origin>=0;
            const bool trade=m_villages.trade_open(), container=m_container_session.is_open();
            panel.kind=m_sign_edit?Game_Panel_Frame::Kind::Sign:
                trade?Game_Panel_Frame::Kind::Trade:container?Game_Panel_Frame::Kind::Container:Game_Panel_Frame::Kind::Inventory;
            if(m_sign_edit){
                panel.title=tr("sign.title");
                panel.layout.size={176.f,111.f};
                for(int row=0;row<4;++row)
                    panel.layout.labels.push_back({(row==m_sign_edit->row?"> ":"  ")+m_sign_edit->lines[row]+
                        (row==m_sign_edit->row?"_":""),{12.f,21.f+13.f*row}});
                panel.layout.labels.push_back({tr("sign.rows"),{8.f,80.f}});
                panel.layout.labels.push_back({tr("sign.save"),{8.f,95.f}});
            }else{
            Panel_View v=trade?build_trade_panel():container?build_container_panel():build_inventory_panel();
            panel.layout=std::move(v.layout); panel.slots=std::move(v.slots); panel.title=std::move(v.title);
            const auto carried=(!trade && container)?m_container_session.get_carried():m_inventory_ptr->get_carried_stack();
            if(!carried.is_empty()) panel.carried=make_hud_slot(carried,!trade && !container && m_inventory_ptr->carried_is_infinite());
            if(!trade && !container) panel.layout.preview_model=!view.vulkan && frame.player_model && frame.player_model->preview.model;
            if(!trade && container && m_container_session.get_type()==Block_Entity_Type::Anvil) {
                panel.anvil_can_edit=Anvil::target(m_container_session.get_container_slot(0));
                panel.anvil_editing=m_anvil_name_input.editing(panel.generation);
                if(!v.anvil_offer.result.is_empty()) panel.anvil_token=m_container_session.remember_anvil_display();
            }
            if(panel.layout.enchant_choices && panel.layout.enchant_table_tier>0) {
                panel.enchant_seed=m_enchant_seed; panel.enchant_offers=v.enchant_offers;
                for(size_t i=0;i<3;++i) if(!panel.layout.enchant_enabled[i]) panel.enchant_offers[i].available=false;
            }
            }
        }
        if(m_show_debug_hud) {
            auto& stats=ui->debug.emplace();
            stats.player_position=Game_Frame_View::vector3(frame.logical_feet);
            stats.seed=m_world_settings.seed; stats.generation_folder=m_generation_folder;
            stats.chunks_loaded=frame.chunks_loaded; stats.is_flying=status.flying; stats.is_gliding=status.gliding;
            stats.day_night_normalized_time=env.time;
            if(m_world_generator) stats.biome_name=m_world_generator->get_biome_name(
                static_cast<int>(std::floor(stats.player_position.x)),static_cast<int>(std::floor(stats.player_position.y)),static_cast<int>(std::floor(stats.player_position.z)));
            stats.effects_line=describe_effects(status.effects());
            if(m_show_debug_extended) {
                stats.extended=true;
                stats.tps = m_simulation_tps.value();
                stats.tps_target = 20.f*m_tick.speed();
                stats.tick_backlog = m_tick.backlog_ticks();
                stats.tick_dropped = m_tick.dropped_ticks();
                const Mobs_Update::Mob_Debug_Counts counts = m_mobs.debug_counts();
                stats.hostile_count = counts.hostile;
                stats.passive_count = counts.passive;
                if(m_chunk_manager_ptr) {
                    const Chunk_Manager::Chunk_Work_Stats work = m_chunk_manager_ptr->get_work_stats();
                    stats.chunk_mesh_pending = work.mesh_pending;
                    stats.chunk_mesh_requeued = work.mesh_requeued;
                    stats.chunk_loads_requested = work.loads_requested;
                    stats.chunk_generation_jobs_queued = work.generation_jobs_queued;
                    stats.chunk_mesh_jobs_queued = work.mesh_jobs_queued;
                    stats.chunk_columns_backlogged = work.columns_backlogged;
                }
                stats.target_lines=m_mobs.debug_target_lines();
            }
        }
        frame.ui=std::move(ui);
    }
    publish_panel_state();
    frame.simulation_tick = m_tick.total_ticks();
    frame.world_identity = m_world_identity;
    m_frame_view.publish(std::move(frame));
}

void Game::commit_render_frame(bool vulkan) {
    m_render_frame.publish(m_frame_view.acquire(), m_world_frame.acquire(),
        m_entity_frame.acquire(), vulkan ? m_prepared_chunk_exchange.acquire() : nullptr);
}

void Game::reset_player_interpolation() {
    m_previous_player_pose = current_player_pose();
    // Respawn/teleport can reset interpolation inside a running tick. Let the
    // regular post-tick publication expose the completed player/HUD state.
    if (!simulation_owns_view()) publish_frame_view();
}

glm::vec3 Game::tick_look_front() const {
    const auto basis = m_input_ptr->tick_look_basis();
    return {basis.front[0], basis.front[1], basis.front[2]};
}

glm::vec3 Game::tick_look_right() const {
    const auto basis = m_input_ptr->tick_look_basis();
    return {basis.right[0], basis.right[1], basis.right[2]};
}

glm::vec3 Game::tick_action_front() const {
    const auto basis = m_input_ptr->tick_action_look_basis();
    return {basis.front[0], basis.front[1], basis.front[2]};
}

glm::vec3 Game::tick_player_eye() const {
    return m_player_ptr->get_position() + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f);
}

void Game::submit_playing_input_while_presenting(float delta_time, bool active, bool player_actions) {
    if(m_dimension_transition.pending() || m_dimension_reload_incomplete)return;
    if(m_simulation_worker.state()!=Simulation_Worker::State::Running)return;
    // No worker start/resume, camera sync, world pointer, or GPU operation.
    // Simulation owns elapsed time; only the latest value-based view crosses.
    const auto step=capture_gameplay_step(delta_time,active,
        player_actions && m_frontend_input_active.load(std::memory_order_acquire));
    m_simulation_worker.submit(step);
}

void Game::update_gameplay(float delta_time, bool simulation_active, bool player_actions) {
    OC_ZONE("Game::update_gameplay");
    poll_iso_capture_result();
    if (m_dimension_reload_incomplete || m_world_event_delivery_failed) return;
    // A pending dimension request owns the next lifecycle boundary. Never
    // resume a parked worker into the source world before consuming it.
    if (m_dimension_transition.pending()) return;
    const auto step=capture_gameplay_step(delta_time,simulation_active,player_actions);
    if (m_simulation_backend_policy.worker(step.view.vulkan) && !m_simulation_worker_unavailable) {
        // Fail closed if a future construction route allows world-owner compute.
        // Its GL context / borrowed Vulkan runtime belong to the frontend.
        if (m_chunk_manager_ptr->legacy_gpu_worldgen_allowed() &&
            !m_chunk_manager_ptr->legacy_gpu_worldgen_graphics_owned())
            throw std::logic_error("Threaded simulation requires graphics-owned legacy column generation");
        using State=Simulation_Worker::State;
        auto state=m_simulation_worker.state();
        if (state==State::Stopped) {
            try {
                m_simulation_worker.start([this](Gameplay_Step_Request request){
                if (m_dimension_transition.pending()) return false;
                advance_gameplay_simulation(request);
                // Paused steps still drain UI and completed chunk jobs. Only
                // lifecycle requests yield ownership to the frontend.
                return !m_dimension_transition.pending();
            });
            } catch (const std::system_error& e) {
                // Failed thread creation leaves the worker Stopped. This is the only
                // safe automatic fallback; an exception inside a tick is not recoverable.
                m_simulation_worker_unavailable=true;
                LOG_WARN(std::string("[Simulation] Worker unavailable, using sequential mode: ")+e.what());
                advance_gameplay_simulation(step);
                sync_gameplay_camera();
                return;
            }
            m_experimental_worker_started=true;
            LOG_INFO(step.view.vulkan ? "[Simulation] Vulkan worker started" :
                     "[Simulation] OpenGL worker started");
            state=State::Parked;
        }
        if (state==State::Parked && !m_dimension_transition.pending()) {
            m_simulation_tps.invalidate(); // parked wall time is not TPS debt
            m_simulation_worker.resume(step);
        } else if (state==State::Running) m_simulation_worker.submit(step);
        // The Vulkan driver lane also services legacy material batches. GL
        // and the diagnostic synchronous Vulkan path retain the local owner.
        if (!step.view.vulkan || !m_async_vulkan_submission)
            m_chunk_manager_ptr->service_graphics_worldgen();
    } else {
        // Sequential mode remains available for diagnosis and Vulkan before
        // hardware acceptance. Park before a fallback or owner change.
        if (m_experimental_worker_started && !park_simulation_for_lifecycle()) return;
        advance_gameplay_simulation(step);
    }
    sync_gameplay_camera();
}

Gameplay_Step_Request Game::capture_gameplay_step(float delta_time, bool simulation_active, bool player_actions) {
    Gameplay_Step_Request step{Gameplay_Step_View::capture(*m_camera_ptr,*m_window_ptr),
        m_sim_frame_delta,delta_time,simulation_active,simulation_active && player_actions &&
        m_window_ptr->is_focused()};
    if (!m_input_ptr->latch_tick_input(step.player_actions, step.view.look)) {
        // No silent loss of mouse/Q edge events when render outpaces TPS.
        static auto last_overflow_warning = std::chrono::steady_clock::time_point{};
        const auto now = std::chrono::steady_clock::now();
        if (last_overflow_warning == std::chrono::steady_clock::time_point{} ||
            now - last_overflow_warning > std::chrono::seconds(1)) {
            LOG_WARN("Simulation input edge queue is full; new clicks could not be queued");
            last_overflow_warning = now;
        }
    }
    return step;
}

bool Game::advance_gameplay_simulation(Gameplay_Step_Request step) {
    const auto step_time = Game_Frame_View::Clock::now();
    // This scope also covers UI commands outside Tick::Input (e.g. waypoint
    // teleport). They must not access the frontend camera or publish a half-step.
    struct Step_Owner_Scope {
        bool& active;
        explicit Step_Owner_Scope(bool& flag):active(flag){active=true;}
        ~Step_Owner_Scope(){active=false;}
    } owner_scope(m_in_simulation_step);
    validate_world_container();
    (void)recover_detached_container_cursor();
    if (m_tick.has_carried_events()) {
        // Finish accepted effects before consuming fresh UI/world commands.
        // Callbacks still observe the view and tick that produced the effects.
        if (step.active) m_tick.defer_frame_for_event_delivery(step.elapsed);
        else { m_tick.pause(); m_tick.service_ready_events(); }
        sample_simulation_telemetry();
        publish_frame_view(m_simulation_step_view,step_time);
        publish_world_frame(m_simulation_step_view);
        commit_render_frame(m_simulation_step_view.vulkan);
        return true;
    }
    m_simulation_step_view=step.view;
    step.player_actions=dispatch_gameplay_step(step.active,step.player_actions,
        [this]{return !m_frontend_input_active.load(std::memory_order_acquire) || m_inventory_panel_open.load() || is_container_open() || minimap_panel_open() || m_crypt_menu;},
        [this]{return process_gameplay_frame_commands();},
        [this]{m_gameplay_inputs.reset();},
        [this,&step]{process_ui_actions(step.view.width,step.view.height);});
    if (!step.player_actions) {
        m_input_ptr->cancel_pending_tick_input(step.view.look);
        m_mobs.clear_ride_input();
    }
    process_tick_controls();
    if (step.active && m_chunk_manager_ptr && !m_pending_portal_companions.empty())
        m_mobs.place_portal_companions(m_pending_portal_companions,m_pending_companion_landing,*m_chunk_manager_ptr);
    m_tick_player_actions=step.player_actions;
    if(!m_tick_player_actions||is_container_open())m_shield_guard.reset();
    if (!m_tick_player_actions || is_container_open()) {m_bow_charge=m_drink_progress=0.f;m_use_slot=-1;m_use_item=Block_Types::Air;}
    if (!step.active) {
        if(m_audio_active)reset_audio_world();
        m_audio.beginTick();
        m_tick.pause();
        m_tick.service_ready_events();
        sample_simulation_telemetry();
        m_previous_player_pose=current_player_pose();
        publish_frame_view(step.view);
        m_chunk_manager_ptr->drain_deferred_gpu_claim_cancels();
        m_chunk_manager_ptr->drain_gpu_claim_publications();
        m_chunk_manager_ptr->drain_gpu_chunk_promotion_cancels();
        m_chunk_manager_ptr->drain_gpu_promotion_requests();
        m_chunk_manager_ptr->drain_gpu_promotion_commits();
        m_chunk_manager_ptr->drain_gpu_persistence_regions();
        m_chunk_manager_ptr->drain_retired_gpu_chunk_releases();
        m_chunk_manager_ptr->collect_finished_chunks();
        m_chunk_manager_ptr->collect_finished_mesh_jobs();
        publish_world_frame(step.view);
        commit_render_frame(step.view.vulkan);
        return false;
    }
    m_audio_active=true;
    m_audio.setWorldProbe(this,[](void* self,glm::ivec3 cell)->int{
        auto& game=*static_cast<Game*>(self);if(!game.m_chunk_manager_ptr)return -1;
        glm::ivec3 local;auto* c=audio_chunk(*game.m_chunk_manager_ptr,cell,local);
        if(!c)return -1;const auto& props=get_block_props(c->get_block(local.x,local.y,local.z));
        return props.is_solid?1:0;
    });
    const auto front=Game_Frame_View::vector3(step.view.look.front);
    const auto up=Game_Frame_View::vector3(step.view.look.up);
    m_audio.listener(tick_player_eye(),front,up);
    m_tick.run_frame(step.elapsed);
    sample_simulation_telemetry();
    m_player_model.ensure_loaded();
    m_player_model.update(step.presentation_delta, visual_player_pose().feet, glm::degrees(std::atan2(front.x, front.z)),
                          m_player_ptr->get_horizontal_speed() > 0.3f);
    publish_frame_view(step.view, step_time);
    m_audio.listener(tick_player_eye(),front,up);
    const auto player_pos = m_player_ptr->get_position();
    m_chunk_manager_ptr->update_player_position(player_pos.x, player_pos.y, player_pos.z);
    for (const glm::ivec3& position : m_chunk_manager_ptr->take_unloaded_chunk_positions()) {
        m_renderer_ptr->invalidate_chunk_cache(position);
        m_vulkan_feed_lifecycle.chunkUnloaded({(m_world_generator?static_cast<int32_t>(m_world_generator->get_dimension_id()):0), position.x, position.y, position.z}, m_vulkan_feed_source_generation);
    }
    publish_world_frame(step.view);
    commit_render_frame(step.view.vulkan);
    return true;
}

void Game::sample_simulation_telemetry() {
    const auto ticks_now = m_tick.total_ticks();
    if (!m_simulation_tps.sample(ticks_now)) return;
    if (std::getenv("OPTICRAFT_TICK_TELEMETRY")) {
        std::cout << "\n[TICK] tps=" << m_simulation_tps.value() << " target=" << 20.0f * m_tick.speed()
                  << " total=" << ticks_now << " dropped=" << m_tick.dropped_ticks()
                  << " debt=" << m_tick.backlog_ticks() << " pending=" << m_tick.events().pending()
                  << " event_peak=" << m_tick.events().stats().high_water
                  << " event_delivered=" << m_tick.events().stats().delivered
                  << " event_budget_hits=" << m_tick.events().stats().budget_hits
              << " event_continuation_slices=" << m_tick.events().stats().continuation_slices << std::endl;
        for (const auto& t : m_tick.take_timings())
            std::cout << "[TICK_SYSTEM] " << t.name << " calls=" << t.calls
                      << " mean_ms=" << t.total_ms / t.calls << " max_ms=" << t.max_ms << '\n';
    }
}

void Game::sync_gameplay_camera() {
    // Do not move the frontend into a half-published simulation step.
    const auto frame=m_render_frame.acquire();
    if (frame && frame->game)
        m_camera_ptr->set_position(Game_Frame_View::vector3(frame->game->logical_eye));
}

void Game::tick_beacons(){
    if(!m_player_ptr->is_alive()||m_spectator){m_beacon_views.clear();return;}
    std::vector<Chunk_Manager::Beacon_Pulse> pulses;
    const auto position=m_player_ptr->get_position();
    m_chunk_manager_ptr->nearby_expedition_beacons(position,pulses);
    m_beacon_views.clear();
    unsigned mask=0;
    for(const auto& pulse:pulses){
        if(m_beacon_views.size()<8)m_beacon_views.push_back(pulse.position);
        if(!Beacon_Logic::in_range(position,pulse.position,pulse.tier))continue;
        mask|=1u<<pulse.focus;
        if(pulse.tier==4)mask|=8u;
    }
    auto& effects=m_player_ptr->effects();
    for(unsigned i=0;i<Beacon_Logic::choices.size();++i)
        if(mask&(1u<<i))effects.apply(Beacon_Logic::choices[i],Beacon_Logic::effect_seconds,0);
    if(mask&8u)effects.apply(Status_Effect::Regeneration,Beacon_Logic::effect_seconds,0);
    if(mask!=m_beacon_effect_mask&&std::getenv("OPTICRAFT_CMDFILE"))
        LOG_INFO("[Beacon] Nearby effect mask "+std::to_string(mask));
    m_beacon_effect_mask=mask;
}
void Game::reset_audio_world(){
    m_beacon_views.clear();m_beacon_effect_mask=0;m_active_record.reset();m_audio.reset();m_audio.setWorldProbe(nullptr,nullptr);m_audio_enclosure=0.f;m_audio_eat_timer=0.f;m_audio_selected=-1;m_audio_active=false;m_audio_pose_valid=false;m_audio_step=0.f;
    m_echo_step=0.f;
    m_audio_ambient_timer=0.f;m_audio_mob_timer=0.f;m_audio_sequence=m_audio_mob_sequence=0;m_audio_surf_timer=0.f;m_audio_surf=0.f;m_audio_mining_timer=0.f;
}
void Game::tick_audio(float dt){
    if(!m_audio.available()||m_audio.volume()<=0.f)return;
    m_audio_active=true;
    using S=Audio::Sound;
    auto p=m_player_ptr->get_position();auto eye=tick_player_eye();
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
            if(m_player_ptr->is_riding())m_audio.play(m_row_boats.ridden()?S::Splash:m_mobs.riding_slime()?S::SlimeJelly:S::Hoof,p-glm::vec3(0,1,0),.40f,1);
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
    if(m_active_record){
        const auto pos=*m_active_record;
        auto d=glm::vec3(pos)+glm::vec3(.5f)-eye;
        const auto* record=static_cast<const Chunk_Manager&>(*m_chunk_manager_ptr).get_block_entity(pos.x,pos.y,pos.z);
        if(!m_audio.recordPlaying()||glm::dot(d,d)>32.f*32.f||!record||record->type!=Block_Entity_Type::Record_Player||
           record->slots.size()!=1||!Record_Player::valid_disc(record->slots[0])||
           m_chunk_manager_ptr->get_block_world(pos.x,pos.y,pos.z)!=Block_Types::Record_Player){
            m_audio.stopRecord();m_active_record.reset();
        }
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
    m_player_ptr->tick_absorption(); // once per simulation step, including vehicle ticks
    const int health_before=m_player_ptr->get_health();
    auto move = m_tick_player_actions && !is_container_open() && !m_mobs.is_riding()
        ? m_input_ptr->get_tick_movement_input() : Input_Manager::Move_Input{};
    if(!m_player_ptr->is_alive()&&m_row_boats.ridden())dismount_row_boat(false);
    if(!m_row_boats.boats().empty()){
        m_row_boats.tick(m_player_ptr->get_position(),move.forward,move.strafe,
            [this](glm::ivec3 p){return boat_cell(p);},[this](glm::vec3 p){return boat_rider_fits(p);});
        if(const auto* b=m_row_boats.ridden()){
            const auto seat=b->position+glm::vec3(0,Row_Boats::seat_height,0);
            if(boat_rider_fits(seat))m_player_ptr->set_position(seat);
            else dismount_row_boat(true);
            return;
        }
    }
    if(!m_player_ptr->is_alive()&&m_rail_carts.ridden())dismount_rail_cart(false);
    if(!m_rail_carts.carts().empty()){
        const auto before=m_player_ptr->get_position();
        const auto heading=tick_look_front();
        const auto forward=glm::vec3(heading.x,0,heading.z);
        const auto walk=(m_tick_player_actions && !m_spectator && !is_container_open() && m_player_ptr->is_alive())
            ? forward*move.forward+tick_look_right()*move.strafe : glm::vec3(0);
        m_rail_carts.tick(before,{move.forward,move.strafe,walk},[&](glm::ivec3 at){
            return inspect_block_at(at.x,at.y,at.z);
        },[&](glm::ivec3 at){return m_chunk_manager_ptr->get_block_meta_world(at.x,at.y,at.z);});
        if(m_rail_carts.activator_eject([&](glm::ivec3 at){return inspect_block_at(at.x,at.y,at.z);}))
            dismount_rail_cart(true);
        if(m_freight_cargo && !freight_cargo_reachable())close_container();
        if(const auto* ride=m_rail_carts.ridden()){
            const auto seat=ride->position()+glm::vec3(0,Rail_Carts::seat_height,0);
            if(m_player_ptr->check_collision(seat,*m_chunk_manager_ptr))dismount_rail_cart(true);
            else {
                m_player_ptr->set_position(seat);
                return; // the vehicle owns rider movement this tick
            }
        }
    }
    m_player_ptr->set_movement_input(move, tick_look_front(), tick_look_right());
    if (!m_tick_player_actions || is_container_open()) m_mobs.clear_ride_input();
    const auto wing=m_inventory_ptr->get_armor_slot(1);
    const bool was_gliding=m_player_ptr->is_gliding();
    m_player_ptr->set_airfoil_equipped(m_game_mode==Game_Mode::Survival&&!m_spectator&&
        !wing.is_empty()&&wing.type==Block_Types::Rift_Airfoil&&wing.damage+1<effective_max_durability(wing));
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
    const float prior_vertical_speed=m_player_ptr->get_velocity().y;
    const auto step_start=m_player_ptr->get_position();
    if (!m_dimension_landing) {
        OC_ZONE("Gameplay::player update");
        constexpr int substeps = 3;
        for (int i=0; i<substeps; ++i) {
            m_player_ptr->set_movement_input(move, tick_look_front(), tick_look_right());
            m_player_ptr->update(delta_time / substeps, *m_chunk_manager_ptr);
            if (!m_player_ptr->is_alive()) break;
        }
    }

    const bool echo_move=m_logic.has_echo_sensors()&&!m_dimension_landing&&!m_spectator&&!m_mobs.is_riding();
    if(echo_move&&!was_grounded&&prior_vertical_speed<-1.6f&&m_player_ptr->is_alive()&&
       m_player_ptr->is_on_ground()&&!m_player_ptr->is_flying()&&!m_player_ptr->is_in_liquid()){
        const auto world=make_chunk_world(*m_chunk_manager_ptr);
        m_logic.notify_landing_vibration(world,m_player_ptr->get_position());
    }
    if(echo_move&&
       m_player_ptr->is_alive()&&was_grounded&&m_player_ptr->is_on_ground()&&!m_player_ptr->is_crouching()&&
       !m_player_ptr->is_flying()&&!m_player_ptr->is_in_liquid()&&(move.forward!=0.f||move.strafe!=0.f)){
        const auto feet=m_player_ptr->get_position(),d=feet-step_start;
        const float stride=Echo_Sensor::step_stride;
        m_echo_step+=glm::length(glm::vec2(d.x,d.z));
        if(m_echo_step>=stride){
            m_echo_step=std::fmod(m_echo_step,stride);
            const auto world=make_chunk_world(*m_chunk_manager_ptr);
            m_logic.notify_step_vibration(world,feet);
        }
    }else m_echo_step=0.f;

    m_inventory_ptr->wear_airfoil(m_player_ptr->take_airfoil_wear());
    if(!was_gliding&&m_player_ptr->is_gliding()&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Airfoil] Deployed");
    if(was_gliding&&!m_player_ptr->is_gliding()&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Airfoil] Closed");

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
        if(m_container_session.get_type()==Block_Entity_Type::Signal_Chest){
            m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),std::nullopt);
            close_container();
        }
        m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);
        m_minimap.add_waypoint(m_player_ptr->get_position(),true);
        m_fishing_line.reset();
        m_shield_guard.reset();
        m_player_ptr->respawn(m_spawn_position);
        reset_audio_world();
        m_audio.play(Audio::Sound::Death,glm::vec3(0),.8f,4,true);
        reset_player_interpolation();
        m_block_interaction_ptr->cancel_actions();
    }
    // Horse physics and seat updates share the fixed world step.
    apply_mob_result(m_mobs.update_frame(delta_time, mob_view(), mob_blocked_fn(), *m_chunk_manager_ptr));

 }

namespace {
std::mt19937& fishing_rng() {
    static thread_local std::mt19937 rng(std::random_device{}());
    return rng;
}
}

void Game::use_fishing_rod(glm::vec3 eye,int slot) {
    if(!m_fishing_line){
        m_fishing_line=Fishing_Line::cast(eye,tick_action_front(),slot);
        if(std::getenv("OPTICRAFT_CMDFILE"))
            LOG_INFO(slot==Fishing_Line::offhand_slot?"[Fishing] Cast offhand":"[Fishing] Cast main");
        m_audio.play(Audio::Sound::Throw,eye,.5f,2,true);
        return;
    }
    if(!m_fishing_line->still_held(m_inventory_ptr->get_selected_index(),
                                   m_inventory_ptr->get_selected_block(),m_inventory_ptr->offhand().type)){
        m_fishing_line.reset();return;
    }
    if(m_fishing_line->slot!=slot)return;
    const bool other=m_fishing_line->offhand();
    if(m_fishing_line->phase==Fishing_Line::Phase::Item){
        if(m_dropped_items_ptr->reel_fishing_item(m_fishing_line->hooked_item,eye,Fishing_Line::max_range)){
            if(m_game_mode==Game_Mode::Survival&&
               (other?m_inventory_ptr->damage_offhand(1):m_inventory_ptr->damage_selected_tool()))
                m_audio.play(Audio::Sound::ToolBreak,eye,.8f,3,true);
            else m_audio.play(Audio::Sound::Throw,eye,.45f,2,true);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Fishing] Reeled item");
        }
        m_fishing_line.reset();return;
    }
    const bool hooked=m_fishing_line->phase==Fishing_Line::Phase::Bite;
    const auto position=m_fishing_line->position;
    if(hooked&&m_game_mode==Game_Mode::Survival){
        auto& rng=fishing_rng();
        const auto type=Fishing_Loot::select(std::uniform_int_distribution<unsigned>(0,99)(rng),rng());
        Item_Stack catch_item{type,1};
        if(type==Block_Types::Enchanted_Book)catch_item.enchant_durability=1;
        try {
            if(!m_inventory_ptr->try_add_stack_exact(catch_item)){
                // Full inventory is not a lost catch: spawn it at the player.
                m_dropped_items_ptr->spawn(catch_item,eye,glm::vec3(0,.5f,0),.25f);
            }
        } catch(const std::bad_alloc&) { return; } // no XP or wear before the catch is placed
        m_inventory_ptr->add_xp(1+int(rng()%6u));
        if(type==Block_Types::Raw_Fish)award_advancement(Advancements::Id::Fish);
        if(other?m_inventory_ptr->damage_offhand(1):m_inventory_ptr->damage_selected_tool())
            m_audio.play(Audio::Sound::ToolBreak,eye,.8f,3,true);
        push_chat_message(tr("fishing.caught",{get_block_props(type).name}));
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Fishing] Catch: "+get_block_props(type).name);
    }
    m_fishing_line.reset();
    if(hooked)m_audio.play(Audio::Sound::Splash,position,.7f,3);
}

void Game::tick_fishing_line() {
    if(!m_fishing_line)return;
    if(m_spectator||!m_player_ptr->is_alive()||m_dimension_transition.pending()||
       !m_fishing_line->still_held(m_inventory_ptr->get_selected_index(),
                                   m_inventory_ptr->get_selected_block(),m_inventory_ptr->offhand().type)){
        m_fishing_line.reset();return;
    }
    const auto eye=tick_player_eye();
    if(m_fishing_line->phase==Fishing_Line::Phase::Item){
        if(!m_fishing_line->follow(eye,m_dropped_items_ptr->hooked_item_center(m_fishing_line->hooked_item)))
            m_fishing_line.reset();
        return;
    }
    const auto sample=[&](glm::ivec3 p)->std::optional<Fishing_Line::Cell>{
        const auto tile=inspect_block_at(p.x,p.y,p.z);
        if(!tile)return {};
        const bool water=*tile==Block_Types::Water;
        if(!water)return Fishing_Line::Cell{false,get_block_props(*tile).is_solid||*tile==Block_Types::Lava,0.f};
        const auto meta=m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z);
        const unsigned level=meta&Block_Meta::fluid_level_mask;
        return Fishing_Line::Cell{true,false,(meta&Block_Meta::fluid_falling_bit)?.95f:(8-level)*.119f};
    };
    const auto wait=[] {
        if(std::getenv("OPTICRAFT_CMDFILE")&&std::getenv("OPTICRAFT_FISHING_SMOKE"))return 100u;
        return std::uniform_int_distribution<unsigned>(100,600)(fishing_rng());
    };
    const auto trace=[&](glm::vec3 start,glm::vec3 travel,float cap)->std::optional<Fishing_Item_Hook::Contact>{
        const auto hit=m_dropped_items_ptr->trace_fishing_item(start,travel,cap);
        if(!hit)return {};
        // The fine ray guards both a grazing solid corner and the expanded item
        // box reaching through a wall. Only pay this cost after an item contact.
        const auto delta=hit->center-start;
        const float distance=glm::length(delta);
        const auto block=Raycast::cast(start,delta,distance,*m_chunk_manager_ptr);
        if(block.hit)return {};
        return hit;
    };
    const auto event=m_fishing_line->tick(eye,sample,wait,m_weather.get_weather()==Weather::Rain,trace);
    if(!event){m_fishing_line.reset();return;}
    if(std::getenv("OPTICRAFT_CMDFILE")){
        if(*event==Fishing_Line::Event::Landed)LOG_INFO("[Fishing] Float landed");
        if(*event==Fishing_Line::Event::Nibble)LOG_INFO("[Fishing] Bite");
        if(*event==Fishing_Line::Event::Item_Hooked)LOG_INFO("[Fishing] Hooked item");
    }
    if(*event==Fishing_Line::Event::Landed||*event==Fishing_Line::Event::Nibble)
        m_audio.play(Audio::Sound::Splash,m_fishing_line->position,*event==Fishing_Line::Event::Nibble?.85f:.5f,2);
}

std::optional<Row_Boats::Cell> Game::boat_cell(glm::ivec3 p) const {
    const auto type=inspect_block_at(p.x,p.y,p.z);
    if(!type)return {};
    return Row_Boats::Cell{*type,m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z),get_block_props(*type).is_solid};
}

bool Game::boat_rider_fits(glm::vec3 feet) const {
    constexpr float margin=Config::player_width*.5f-.015f;
    for(float dx:{-margin,margin})for(float dz:{-margin,margin})
        for(float y:{feet.y,feet.y+Config::player_height-.02f}){
            const glm::ivec3 p(glm::floor(glm::vec3(feet.x+dx,y,feet.z+dz)));
            const auto cell=boat_cell(p);
            if(!cell||cell->type==Block_Types::Lava)return false;
        }
    return !m_player_ptr->check_collision(feet,*m_chunk_manager_ptr);
}

void Game::load_sign_text(){
    m_sign_edit.reset();
    if(!m_sign_text.open(dimension_data_file("sign_text")))LOG_ERROR("Invalid sign text snapshot");
}

bool Game::use_sign(glm::vec3 eye,glm::vec3 look){
    const auto hit=Raycast::cast(eye,look,5.f,*m_chunk_manager_ptr);
    if(!hit.hit)return false;
    const auto shape=get_block_props(hit.block_type).shape;
    if(shape!=Block_Shape::Sign&&shape!=Block_Shape::HangingSign)return false;
    const glm::ivec3 p(hit.block_x,hit.block_y,hit.block_z);
    if(!m_sign_text.available()||!inspect_block_at(p.x,p.y,p.z))return true;
    m_block_interaction_ptr->cancel_actions();
    m_sign_edit=Sign_Text::Draft{};
    m_sign_edit->p=p;
    if(auto saved=m_sign_text.get(p))m_sign_edit->lines=*saved;
    m_ui_actions.reset_session();m_gameplay_inputs.reset();
    publish_panel_state();
    return true;
}

bool Game::post_sign_input(Simulation_Ui_Action_Inbox::Kind kind,char32_t cp){
    const auto& panel=m_frame_input_targets.shown().panel;
    if(panel.kind!=Game_Panel_Frame::Kind::Sign)return false;
    Simulation_Ui_Action_Inbox::Action a;a.kind=kind;a.codepoint=cp;
    return m_ui_actions.post({panel.generation},a)==Simulation_Ui_Action_Inbox::Post_Result::Accepted;
}
bool Game::handle_sign_input(){
    if(m_frame_input_targets.shown().panel.kind!=Game_Panel_Frame::Kind::Sign)return false;
    using K=Simulation_Ui_Action_Inbox::Kind;
    if(m_input_ptr->is_key_pressed(GLFW_KEY_ESCAPE))post_sign_input(K::Sign_Cancel);
    else if(m_input_ptr->is_key_pressed(GLFW_KEY_ENTER)||m_input_ptr->is_key_pressed(GLFW_KEY_KP_ENTER))post_sign_input(K::Sign_Save);
    else if(m_input_ptr->is_key_pressed(GLFW_KEY_UP))post_sign_input(K::Sign_Up);
    else if(m_input_ptr->is_key_pressed(GLFW_KEY_DOWN)||m_input_ptr->is_key_pressed(GLFW_KEY_TAB))post_sign_input(K::Sign_Down);
    else if(m_input_ptr->is_key_pressed(GLFW_KEY_BACKSPACE))post_sign_input(K::Sign_Backspace);
    return true;
}

void Game::apply_sign_input(const Simulation_Ui_Action_Inbox::Action& a){
    if(!m_sign_edit)return;
    using K=Simulation_Ui_Action_Inbox::Kind;
    if(a.kind==K::Sign_Cancel){close_container();return;}
    const auto p=m_sign_edit->p;
    const auto block=inspect_block_at(p.x,p.y,p.z);
    if(!block||!m_player_ptr||!m_player_ptr->is_alive()||m_spectator||
       glm::distance(tick_player_eye(),glm::vec3(p)+glm::vec3(.5f))>5.6f){close_container();return;}
    const auto shape=get_block_props(*block).shape;
    if(shape!=Block_Shape::Sign&&shape!=Block_Shape::HangingSign){close_container();return;}
    if(a.kind==K::Sign_Character)m_sign_edit->add(a.codepoint);
    else if(a.kind==K::Sign_Backspace)m_sign_edit->backspace();
    else if(a.kind==K::Sign_Up)m_sign_edit->step(-1);
    else if(a.kind==K::Sign_Down)m_sign_edit->step(1);
    else if(a.kind==K::Sign_Save){
        if(m_sign_text.set(p,m_sign_edit->lines)){
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Sign] Saved");
            close_container();
        }else push_chat_message(tr("sign.cannot_save"));
    }
}

void Game::load_item_frames(){
    if(!m_item_frames.open(dimension_data_file("item_frames")))
        LOG_ERROR("Item frame file is invalid; its previous data was left unchanged.");
}

void Game::tick_item_frame_support(){
    if(m_item_frames.frames().empty())return;
    const auto removed=m_item_frames.audit(m_player_ptr->get_position(),[&](const Item_Frames::Frame& f){
        const auto wall=f.support,cell=f.cell();
        const auto a=inspect_block_at(wall.x,wall.y,wall.z),b=inspect_block_at(cell.x,cell.y,cell.z);
        if(!a||!b)return false; // chunk absence must never drop owned items
        const auto& surface=get_block_props(*a);
        return !surface.is_solid||surface.shape!=Block_Shape::None||*b!=Block_Types::Air;
    },[&](const Item_Frames::Frame& f){
        try{
            const std::array<Item_Stack,2> loot{{{Block_Types::Item_Frame,1},f.item}};
            std::function<void()> emit;
            if(!m_dropped_items_ptr->prepare_mob_rewards(f.center(),loot,0,emit))return false;
            emit();
            return true;
        }catch(const std::bad_alloc&){return false;}
    });
    if(removed&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Frame] Detached");
}

bool Game::use_item_frame(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left){
    using B=Block_Types;
    if(!m_item_frames.available()||m_mobs.is_riding()||m_dimension_transition.pending())return false;
    if(m_item_frames.frames().empty()&&held!=B::Item_Frame)return false;
    constexpr float range=4.5f;
    const auto block=Raycast::cast(eye,look,range,*m_chunk_manager_ptr);
    const float maximum=block.hit?std::min(range,block.distance+.01f):range;
    if(const auto hit=m_item_frames.aim(eye,look,maximum)){
        const auto& f=m_item_frames.frames()[hit->index];const auto wall=f.support;
        const auto at=f.center();
        if(!inspect_block_at(wall.x,wall.y,wall.z))return false;
        // A stand in front of this wall retains its own ordinary interaction.
        if(const auto s=m_armor_stands.aim(eye,look,hit->distance-.001f);s)return false;
        try{
            if(right){
                if(!f.item.is_empty()){
                    if(m_item_frames.rotate(hit->index)){
                        m_audio.play(Audio::Sound::Cloth,at,.4f,2);
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Frame] Rotated");
                    }
                }else if(held!=B::Air&&held!=B::Item_Frame){
                    auto piece=m_inventory_ptr->get_selected_stack();piece.count=1;
                    // Even Creative transfers an existing packed coffer; do not copy its storage.
                    auto& stack=*m_inventory_ptr->get_panel_slot_mutable(
                        Inventory::k_panel_hotbar_start+size_t(m_inventory_ptr->get_selected_index()));
                    if(stack.coffer){
                        if(m_item_frames.display(hit->index,std::move(piece))){
                            stack={};
                            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Frame] Displayed");
                        }
                    }else if(m_inventory_ptr->use_selected_after_commit(held,[&]{
                        return m_item_frames.display(hit->index,std::move(piece));
                    })){
                        m_audio.play(Audio::Sound::Cloth,at,.5f,2);
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Frame] Displayed");
                    }
                }
            }else if(left){
                const bool survival=m_game_mode==Game_Mode::Survival;
                std::function<void()> emit;
                if(!f.item.is_empty()){
                    if(m_item_frames.take(hit->index,[&](const Item_Stack& item){
                       if(!survival)return m_inventory_ptr->try_add_stack_exact(item);
                       return m_dropped_items_ptr->prepare_mob_drop(at,item,emit);
                    })){
                        if(emit)emit();
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Frame] Removed item");
                    }
                }else{
                    if(survival&&!m_dropped_items_ptr->prepare_mob_drop(at,{B::Item_Frame,1},emit))return true;
                    if(m_item_frames.erase(hit->index)){
                        if(emit)emit();
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Frame] Removed frame");
                    }
                }
            }
        }catch(const std::bad_alloc&){}
        return true;
    }
    if(!right||held!=B::Item_Frame)return false;
    if(!block.hit)return true;
    const glm::ivec3 wall(block.block_x,block.block_y,block.block_z),cell(block.place_x,block.place_y,block.place_z);
    const auto side=Item_Frames::face(cell-wall);
    const auto& surface=get_block_props(block.block_type);
    if(!side||!surface.is_solid||surface.shape!=Block_Shape::None||
       inspect_block_at(cell.x,cell.y,cell.z)!=B::Air)return true;
    try{
        if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_item_frames.place(wall,*side);})){
            m_audio.play(Audio::Sound::Cloth,glm::vec3(cell)+glm::vec3(.5f),.5f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Frame] Placed");
        }
    }catch(const std::bad_alloc&){}
    return true;
}

void Game::load_armor_stands(){
    if(!m_armor_stands.open(dimension_data_file("armor_stands")))
        LOG_ERROR("Armor stand file is invalid; its previous data was left unchanged.");
}

bool Game::use_armor_stand(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left){
    using B=Block_Types;
    if(!m_armor_stands.available()||m_mobs.is_riding()||m_dimension_transition.pending())return false;
    if(m_armor_stands.stands().empty()&&held!=B::Armor_Display)return false;
    constexpr float reach=4.5f;
    const auto block=Raycast::cast(eye,look,reach,*m_chunk_manager_ptr);
    if(const auto hit=m_armor_stands.aim(eye,look,block.hit?std::min(reach,block.distance+.015f):reach)){
        const auto& stand=m_armor_stands.stands()[hit->index];
        if(!inspect_block_at(stand.cell.x,stand.cell.y,stand.cell.z))return false;
        const glm::vec3 at=stand.base()+glm::vec3(0,.58f,0);
        try{
            if(right){
                if(held==B::Air){
                    if(m_armor_stands.take(hit->index,hit->region,[&](const Item_Stack& item){
                       return m_inventory_ptr->try_add_stack_exact(item);
                    })){
                        m_audio.play(Audio::Sound::Cloth,at,.65f,2);
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Stand] Armor retrieved");
                    }
                }else if(const auto slot=Armor_Stands::gear_slot(held)){
                    auto piece=m_inventory_ptr->get_selected_stack();piece.count=1;
                    if(m_inventory_ptr->use_selected_after_commit(held,[&]{
                        return m_armor_stands.equip(hit->index,*slot,std::move(piece));
                    })){
                        m_audio.play(Audio::Sound::Cloth,at,.65f,2);
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Stand] Armor displayed");
                    }
                }
            }else if(left){
                const bool survival=m_game_mode==Game_Mode::Survival;
                if(!survival&&std::ranges::any_of(stand.gear,[](const auto& item){return !item.is_empty();})){
                    push_chat_message("Remove the armor before dismantling the stand in Creative.");
                    return true;
                }
                std::function<void()> publish;
                if(survival){
                    std::array<Item_Stack,5> loot{};
                    loot[0]={B::Armor_Display,1};
                    for(unsigned i=0;i<4;++i)loot[i+1]=stand.gear[i];
                    if(!m_dropped_items_ptr->prepare_mob_rewards(at,loot,0,publish))return true;
                }
                if(m_armor_stands.erase(hit->index)){
                    if(publish)publish();
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Stand] Dismantled");
                }
            }
        }catch(const std::bad_alloc&){}
        return true;
    }
    if(!right||held!=B::Armor_Display)return false;
    if(!block.hit||block.place_y!=block.block_y+1||block.place_x!=block.block_x||block.place_z!=block.block_z)return true;
    const glm::ivec3 p(block.place_x,block.place_y,block.place_z);
    if(m_armor_stands.check_placement(p,
        [this](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z);},
        [this](glm::ivec3 q){return m_player_ptr->intersects_block_aabb(q.x,q.y,q.z);})
        !=Armor_Stands::Placement::Ready)return true;
    try{
        if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_armor_stands.place(p,Armor_Stands::facing_for(look));})){
            m_audio.play(Audio::Sound::Cloth,glm::vec3(p)+glm::vec3(.5f),.55f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Stand] Placed");
        }
    }catch(const std::bad_alloc&){}
    return true;
}

void Game::load_row_boats(){
    if(!m_row_boats.open(dimension_data_file("row_boats")))
        LOG_ERROR("Row boat file is invalid; its previous data was left unchanged.");
}

void Game::dismount_row_boat(bool find_exit){
    const auto* boat=m_row_boats.ridden();if(!boat)return;
    if(find_exit){
        const auto f=boat->forward();const glm::vec3 r{-f.z,0,f.x};
        std::optional<glm::vec3> wet;
        bool found=false;
        for(float d:{1.05f,1.6f})for(auto offset:{r,-r,-f,f}){
            if(found)break;
            auto candidate=boat->position+d*offset;
            for(float dy:{.18f,1.02f,-.46f}){
                candidate.y=boat->position.y+dy;
                if(!boat_rider_fits(candidate))continue;
                const auto below=boat_cell(glm::ivec3(glm::floor(candidate-glm::vec3(0,.24f,0))));
                if(!below)continue;
                if(below->solid){m_player_ptr->set_position(candidate);found=true;break;}
                if(below->type==Block_Types::Water&&!wet)wet=candidate;
            }
            if(found)break;
        }
        if(!found){
            if(!wet)return; // remain aboard if there is no safe exit
            m_player_ptr->set_position(*wet);
        }
    }
    m_row_boats.leave();m_player_ptr->set_riding(false);reset_player_interpolation();
    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Disembarked");
}

bool Game::use_row_boat(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left){
    if(!m_row_boats.available()||m_mobs.is_riding()||m_rail_carts.ridden()||m_dimension_transition.pending())return false;
    if(m_row_boats.boats().empty()&&held!=Block_Types::Row_Boat)return false;
    constexpr float reach=5.f;
    const auto block=Raycast::cast(eye,look,reach,*m_chunk_manager_ptr);
    const float clear=block.hit?std::min(reach,block.distance+.02f):reach;
    if(const auto hit=m_row_boats.aim(eye,look,clear)){
        const auto p=m_row_boats.boats()[hit->index].position;
        if(right){
            const auto seat=p+glm::vec3(0,Row_Boats::seat_height,0);
            if(boat_rider_fits(seat)&&m_row_boats.board(hit->index)){
                m_fishing_line.reset();m_player_ptr->set_position(seat);m_player_ptr->set_riding(true);
                reset_player_interpolation();m_audio.play(Audio::Sound::Splash,p,.55f,2);
                push_chat_message("W/S: row   A/D: turn   Shift: disembark");
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Boarded");
            }
        }else if(left){
            std::function<void()> commit;
            try {
                if(m_game_mode==Game_Mode::Survival&&
                   !m_dropped_items_ptr->prepare_mob_drop(p,{Block_Types::Row_Boat,1},commit))return true;
            }catch(const std::bad_alloc&){return true;}
            if(m_row_boats.erase(hit->index)){
                if(commit)commit();
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Recovered");
            }
        }
        return true;
    }
    if(!right||held!=Block_Types::Row_Boat)return false;
    const auto read=[this](glm::ivec3 q){return boat_cell(q);};
    for(float t=.125f;t<=clear;t+=.125f){
        const auto p=eye+look*t;const glm::ivec3 q(glm::floor(p));
        const auto y=Row_Boats::surface(q,read);
        if(!y||p.y>*y)continue;
        try{
            if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_row_boats.spawn(q,look,read);})){
                m_audio.play(Audio::Sound::Splash,p,.55f,2);
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Placed");
            }
        }catch(const std::bad_alloc&){}
        break;
    }
    return true;
}

void Game::load_rail_carts(){
    if(!m_rail_carts.open(dimension_data_file("rail_carts")))
        LOG_ERROR("Rail cart file is invalid; its previous data was left unchanged.");
}

void Game::dismount_rail_cart(bool find_exit){
    const auto* cart=m_rail_carts.ridden();
    if(!cart)return;
    const auto centre=cart->position();
    const auto forward=cart->direction();
    m_rail_carts.dismount();m_player_ptr->set_riding(false);
    if(find_exit){
        const glm::vec3 right=glm::normalize(glm::cross(forward,glm::vec3(0,1,0)));
        const std::array<glm::vec3,4> offsets{right,-right,-forward,forward};
        const auto resident=[&](glm::vec3 f){
            const glm::ivec3 b(glm::floor(f));
            return inspect_block_at(b.x,b.y,b.z).has_value();
        };
        for(auto side:offsets){
            auto candidate=centre+side*.95f;
            candidate.y=std::floor(centre.y)+.14f;
            if(resident(candidate)&&resident(candidate+glm::vec3(0,m_player_ptr->get_height(),0))&&
               !m_player_ptr->check_collision(candidate,*m_chunk_manager_ptr)){
                m_player_ptr->set_position(candidate);reset_player_interpolation();break;
            }
        }
    }
    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rail] Dismounted");
}

bool Game::freight_cargo_reachable() const {
    const auto* cart=m_rail_carts.hauling(m_freight_cargo);
    if(!cart || !m_player_ptr || !m_player_ptr->is_alive() || m_spectator)return false;
    const auto p=cart->position();
    if(glm::distance(p,m_player_ptr->get_position())>5.25f)return false;
    const auto cell=glm::ivec3(glm::floor(p));
    return inspect_block_at(cell.x,cell.y,cell.z).has_value();
}

bool Game::use_rail_cart(glm::vec3 eye,glm::vec3 look,Block_Types held,bool right,bool left){
    if(!m_rail_carts.available()||m_mobs.is_riding()||m_dimension_transition.pending())return false;
    const bool freight=held==Rail_Carts::freight_item;
    const bool engine=held==Rail_Carts::engine_item;
    const bool hopper=held==Rail_Carts::hopper_item;
    if(m_rail_carts.carts().empty()&&held!=Block_Types::Rail_Cart&&!freight&&!engine&&!hopper)return false;
    constexpr float reach=5.f;
    const auto block=Raycast::cast(eye,look,reach,*m_chunk_manager_ptr);
    const auto hit=m_rail_carts.aim(eye,look,block.hit?std::min(reach,block.distance+.02f):reach);
    if(hit){
        if(right){
            const auto& c=m_rail_carts.carts()[hit->index];
            if(c.engine){
                const auto pos=glm::ivec3(glm::floor(c.position()));
                if(!inspect_block_at(pos.x,pos.y,pos.z))return true;
                if(held==Block_Types::Coal||held==Block_Types::Charcoal){
                    if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_rail_carts.fuel(hit->index,look);})){
                        m_audio.play(Audio::Sound::Metal,c.position(),.65f,2);
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rail Engine] Fueled");
                    }
                }
                push_chat_message(tr("rail.engine_fuel",{std::to_string((c.fuel_ticks+19)/20)}));
                return true;
            }
            if(c.cargo){
                const auto pos=glm::ivec3(glm::floor(c.position()));
                if(!inspect_block_at(pos.x,pos.y,pos.z))return true;
                m_inventory_ptr->retry_container_return();
                if(!recover_detached_container_cursor()||m_inventory_ptr->has_pending_container_return())return true;
                m_freight_cargo=c.cargo;
                m_ui_actions.reset_session();m_container_session.open(*m_freight_cargo);
                m_open_container_paired=nullptr;m_block_interaction_ptr->cancel_actions();
                m_audio.play(Audio::Sound::Chest,c.position(),.65f,2);
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Freight] Opened");
                return true;
            }
            const auto seat=c.position()+glm::vec3(0,Rail_Carts::seat_height,0);
            if(m_player_ptr->check_collision(seat,*m_chunk_manager_ptr))return true;
            if(m_rail_carts.board(hit->index,look)){
                m_fishing_line.reset();m_player_ptr->set_position(seat);m_player_ptr->set_riding(true);
                reset_player_interpolation();
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rail] Boarded");
                m_audio.play(Audio::Sound::Metal,seat,.5f,2);
                push_chat_message(tr("rail.controls"));
            }
        }else if(left){
            const auto& c=m_rail_carts.carts()[hit->index];
            const auto p=c.position();
            const auto cell=glm::ivec3(glm::floor(p));
            if(!inspect_block_at(cell.x,cell.y,cell.z))return true;
            if(c.cargo && c.cargo==m_freight_cargo)return true;
            std::function<void()> commit;
            try{
                if(c.cargo){
                    if(m_game_mode==Game_Mode::Survival){
                        std::vector<Item_Stack> items;
                        items.reserve(c.cargo->slots.size()+1);
                        items.push_back({c.hopper?Rail_Carts::hopper_item:Rail_Carts::freight_item,1});
                        for(const auto& stack:c.cargo->slots)if(!stack.is_empty())items.push_back(stack);
                        if(!m_dropped_items_ptr->prepare_mob_rewards(p,items,0,commit))return true;
                    }else if(std::any_of(c.cargo->slots.begin(),c.cargo->slots.end(),
                                         [](const auto& s){return !s.is_empty();})){
                        push_chat_message(tr("rail.freight_empty_first"));return true;
                    }
                }else if(m_game_mode==Game_Mode::Survival &&
                         !m_dropped_items_ptr->prepare_mob_drop(p,{c.engine?Rail_Carts::engine_item:Block_Types::Rail_Cart,1},commit))return true;
            }catch(const std::bad_alloc&){return true;}
            if(m_rail_carts.erase(hit->index)){
                if(commit)commit();
                m_audio.play(Audio::Sound::Metal,p,.65f,2);
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rail] Recovered");
            }
        }
        return true;
    }
    if(!right||(held!=Block_Types::Rail_Cart&&!freight&&!engine&&!hopper))return false;
    if(!block.hit||!Detector_Rail::track(block.block_type))return false;
    const glm::ivec3 p(block.block_x,block.block_y,block.block_z);
    if(!Rail_Carts::track(p,[&](glm::ivec3 at){return inspect_block_at(at.x,at.y,at.z);},hopper,freight))return true;
    try{
        if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_rail_carts.spawn(p,Rail_Carts::heading_for(look),freight,engine,hopper);})){
            m_audio.play(Audio::Sound::Metal,glm::vec3(p)+glm::vec3(.5f),.6f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rail] Placed");
        }
    }catch(const std::bad_alloc&){}
    return true;
}

std::optional<bool> Game::assemble_guardian(glm::ivec3 head){
    using B=Block_Types;
    if(m_world_settings.dimension!="overworld")return {};
    const auto read=[&](glm::ivec3 p){return inspect_block_at(p.x,p.y,p.z);};
    const auto shape=Golem_Assembly::match(head,read);
    if(!shape)return {};
    const auto blocked=[&](glm::ivec3 p){return m_player_ptr->intersects_block_aabb(p.x,p.y,p.z);};
    const auto support=[](B b){const auto& p=get_block_props(b);return p.is_solid&&p.shape==Block_Shape::None;};
    if(!Golem_Assembly::room(*shape,read,support,blocked))return false;
    const glm::vec3 pos=glm::vec3(shape->foot)+glm::vec3(.5f,0,.5f);
    if(m_mobs.mob_near(pos+glm::vec3(0,1.3f,0),1.4f))return false;
    try {
        const bool snow=shape->kind==Golem_Assembly::Kind::Snow;
        const bool result=m_villages.assemble_golem(pos,snow,[&]{
            std::vector<std::pair<glm::ivec3,B>> writes;
            writes.reserve(shape->blocks().size());
            for(auto p:shape->blocks())writes.emplace_back(p,B::Air);
            std::vector<glm::ivec3> changed;
            return m_chunk_manager_ptr->set_structure_blocks_world(writes,changed);
        });
        if(result&&std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO(snow?"[Snow Guardian] Assembled":"[Golem] Assembled");}catch(...){}
        return result;
    } catch(const std::bad_alloc&) {return false;}
}

bool Game::use_cauldron_at(glm::ivec3 p,Block_Types item){
    using B=Block_Types;
    if(inspect_block_at(p.x,p.y,p.z)!=Cauldron_Logic::block)return false;
    auto& chunks=*m_chunk_manager_ptr;
    const auto old=chunks.get_block_meta_world(p.x,p.y,p.z);
    const bool flask=item==B::Empty_Flask||item==B::Water_Flask;
    const auto change=flask?Cauldron_Logic::flask(item,old):Cauldron_Logic::bucket(item,old);
    if(!change)return true; // не выливаем мимо и не пьём при отказе котла
    auto edit=[&]() noexcept {
        try{return chunks.set_plant_block_world(p,Cauldron_Logic::block,change->level);}
        catch(...){return false;}
    };
    const auto run=+[](void* context) noexcept {return (*static_cast<decltype(edit)*>(context))();};
    const bool gathering=item==B::Iron_Bucket||item==B::Empty_Flask;
    const bool committed=gathering||m_game_mode==Game_Mode::Survival?
        m_inventory_ptr->exchange_resources(item,1,change->result,1,nullptr,nullptr,true,run,&edit)
            ==Inventory::Exchange_Result::Success:edit();
    if(committed){
        m_audio.play(Audio::Sound::Splash,glm::vec3(p)+glm::vec3(.5f),.53f,2);
        if(std::getenv("OPTICRAFT_CMDFILE"))
            LOG_INFO(std::string("[Cauldron] ")+(gathering?"Collected":"Filled")+" level="+std::to_string(change->level));
    }
    return true;
}

bool Game::use_liquid_bucket(glm::vec3 eye,glm::vec3 look,Block_Types item,float entity_distance){
    namespace LB=Liquid_Bucket;
    using B=Block_Types;
    const bool gathering=item==B::Iron_Bucket;
    if(!gathering&&!LB::liquid(LB::contents(item)))return false;
    auto& chunks=*m_chunk_manager_ptr;
    const auto hit=Raycast::cast(eye,look,5.0f,chunks,
        gathering?Raycast::Mode::Bucket_Source:Raycast::Mode::Bucket_Place);
    if(!hit.hit||(entity_distance>=0.f&&entity_distance<hit.distance))return false;
    if(hit.block_type==Cauldron_Logic::block)
        return use_cauldron_at({hit.block_x,hit.block_y,hit.block_z},item);
    const auto shape=get_block_props(hit.block_type).shape;
    if(!gathering&&((!m_player_ptr->is_crouching()&&block_entity_type_for(hit.block_type)!=Block_Entity_Type::None)||
       Bed_Mechanics::is_bed(hit.block_type)||Logic_Manager::is_interactable(hit.block_type)||
       shape==Block_Shape::Door||shape==Block_Shape::Trapdoor||shape==Block_Shape::FenceGate))return false;

    const glm::ivec3 cell=gathering?glm::ivec3(hit.block_x,hit.block_y,hit.block_z)
                                  :glm::ivec3(hit.place_x,hit.place_y,hit.place_z);
    if(!gathering&&cell==glm::ivec3(hit.block_x,hit.block_y,hit.block_z))return false;
    const auto type=inspect_block_at(cell.x,cell.y,cell.z);
    if(!type)return false;
    const auto meta=chunks.get_block_meta_world(cell.x,cell.y,cell.z);
    const auto plan=gathering?LB::collect(*type,meta)
        :LB::pour(item,*type,meta,m_world_settings.dimension=="nether");
    if(!plan)return false;

    // Strict single-cell commit owns recoverable lighting, fluid wakes, mesh
    // invalidation and chunk persistence. No callback runs if the bag is full.
    auto edit=[&]() noexcept {
        try {return plan->steam||chunks.set_plant_block_world(cell,plan->cell,0);}
        catch(...){return false;}
    };
    bool committed=false;
    if(gathering||m_game_mode==Game_Mode::Survival){
        using R=Inventory::Exchange_Result;
        const auto run=+[](void* context) noexcept {return (*static_cast<decltype(edit)*>(context))();};
        committed=m_inventory_ptr->exchange_resources(item,1,plan->result,1,nullptr,nullptr,true,run,&edit)==R::Success;
    }else committed=edit(); // Creative keeps the filled bucket on a successful pour.
    if(committed){
        const auto pos=glm::vec3(cell)+.5f;
        m_audio.play(plan->steam?Audio::Sound::Fire:Audio::Sound::Splash,pos,.67f,2);
        if(plan->steam)push_chat_message(tr("bucket.evaporated"));
        if(std::getenv("OPTICRAFT_CMDFILE")){
            const auto label=plan->steam?"[Bucket] Evaporated":gathering?"[Bucket] Collected":"[Bucket] Poured";
            LOG_INFO(std::string(label)+" "+std::to_string(cell.x)+" "+std::to_string(cell.y)+" "+std::to_string(cell.z));
        }
    }
    return true;
}

bool Game::fill_brewing_flask(glm::vec3 eye,glm::vec3 look){
    using B=Block_Types;
    for(int i=1;i<=36;++i){
        const glm::ivec3 p(glm::floor(eye+look*(float(i)*.125f)));
        const auto b=inspect_block_at(p.x,p.y,p.z);
        if(!b||get_block_props(*b).is_solid)return false;
        if(*b!=B::Water)continue;
        if(m_game_mode==Game_Mode::Creative)return m_inventory_ptr->try_add(B::Water_Flask,1)==1;
        using R=Inventory::Exchange_Result;
        const auto changed=m_inventory_ptr->exchange_resources(B::Empty_Flask,1,B::Water_Flask,1,
            diagnostic_inventory_observer(),this,true);
        if(changed==R::Success)return true;
        if(changed!=R::Full)return false;
        std::function<void()> commit;
        if(!m_dropped_items_ptr->prepare_mob_drop(eye,{B::Water_Flask,1},commit))return false;
        return m_inventory_ptr->use_selected_after_commit(B::Empty_Flask,[&]{commit();return true;});
    }
    return false;
}

bool Game::consume_brew_potion(Block_Types potion,glm::vec3 eye){
    using B=Block_Types;
    const auto info=potion_of(potion);
    if(!info)return false;
    // Build the effect state before committing any inventory change.
    auto next=m_player_ptr->effects();
    next.apply(info->effect,info->duration,info->amplifier);
    if(m_game_mode==Game_Mode::Survival){
        using R=Inventory::Exchange_Result;
        const auto changed=m_inventory_ptr->exchange_resources(potion,1,B::Empty_Flask,1,
            diagnostic_inventory_observer(),this,true);
        if(changed==R::Full){
            std::function<void()> commit;
            if(!m_dropped_items_ptr->prepare_mob_drop(eye,{B::Empty_Flask,1},commit)||
               !m_inventory_ptr->use_selected_after_commit(potion,[&]{commit();return true;}))return false;
        }else if(changed!=R::Success)return false;
    }
    m_player_ptr->effects()=std::move(next);
    return true;
}

bool Game::use_survey_map(){
    auto* slot=m_inventory_ptr->get_panel_slot_mutable(Inventory::k_panel_hotbar_start+
                                                        size_t(m_inventory_ptr->get_selected_index()));
    if(!slot||slot->is_empty()||!m_world_generator)return true;
    auto* map=m_survey_maps.find(slot->survey_id);
    if(slot->type==k_blank_survey_map&&slot->count==1&&m_survey_available){
        const auto pos=m_player_ptr->get_position();
        try{
            map=m_survey_maps.try_create(unsigned(m_world_generator->get_dimension_id()),
                int(std::floor(pos.x)),int(std::floor(pos.z)));
        }catch(const std::bad_alloc&){}
        if(map){
            Item_Stack filled{k_filled_survey_map,1};
            filled.survey_id=map->id;
            *slot=std::move(filled);
            m_survey_dirty=true;
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Survey] Created "+std::to_string(map->id));
        }
    }else if(slot->type!=k_filled_survey_map)return false;
    if(!map){
        push_chat_message(tr("survey.unavailable"));
        return true;
    }
    m_survey_open=m_survey_open==map->id?0:map->id;
    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(m_survey_open?"[Survey] Opened "+std::to_string(m_survey_open):"[Survey] Closed");
    m_audio.play(Audio::Sound::Cloth,{},.5f,2,true);
    m_block_interaction_ptr->cancel_actions();
    return true;
}

void Game::tick_survey_map(){
    if(!m_survey_available||!m_world_generator||m_spectator)return;
    const auto& slot=m_inventory_ptr->get_hotbar_slot(size_t(m_inventory_ptr->get_selected_index()));
    if(slot.type!=k_filled_survey_map||!valid_survey_ref(slot)){m_survey_open=0;return;}
    if(m_survey_open!=slot.survey_id)m_survey_open=0;
    auto* map=m_survey_maps.find(slot.survey_id);
    const auto dim=unsigned(m_world_generator->get_dimension_id());
    if(!map||map->dimension!=dim)return;
    const auto pos=m_player_ptr->get_position();
    const int x=int(std::floor(pos.x)),z=int(std::floor(pos.z));
    if(Survey_Map::Store::survey(*map,dim,x,z,36,[&](int cx,int cz){return m_minimap.survey_pixel(cx,cz);}))
        m_survey_dirty=true;
    // Reuse the surface column cache in cave mode or with the minimap off.
    // At most one nearby column tile every four ticks, never force worldgen.
    if(m_tick.current_tick()%4u==0u&&(!m_minimap.surface_scanning()||!minimap_item_allowed()))
        m_minimap.warm_survey(*m_chunk_manager_ptr,pos,unsigned(m_tick.current_tick()/4u));
}

void Game::tick_player_actions(float delta_time) {
    const glm::vec3 eye = tick_player_eye();
    if(unsigned drop=m_input_ptr->tick_drop_request();drop && !m_spectator && m_player_ptr->is_alive()) {
        auto* selected=m_inventory_ptr->get_panel_slot_mutable(Inventory::k_panel_hotbar_start+size_t(m_inventory_ptr->get_selected_index()));
        if(selected&&!selected->is_empty()) {
            bool published=false;
            try {
                auto stack=*selected;
                if(drop!=2)stack.count=1;
                const auto front=tick_action_front();
                m_dropped_items_ptr->spawn(stack,eye,front*5.f+glm::vec3(0,1.f,0),1.5f);
                selected->count-=stack.count;
                if(selected->count<=0)*selected={};
                published=true;
            } catch(const std::bad_alloc&) { /* no inventory mutation before successful publication */ }
            if(published)m_audio.play(Audio::Sound::Drop,{},.6f,2,true);
        }
    }
    using B=Block_Types;
    const B held=m_inventory_ptr->get_selected_block();
    const bool drinking_milk=held==B::Milk_Bucket;
    const bool drinking=drinking_milk||is_drinkable(held);
    const bool holding_projectile=is_potion(held)||held==B::Bow||held==B::Snowball||held==B::Egg||held==B::Rift_Crystal;
    const bool usable=m_player_ptr->is_alive()&&!m_spectator;
    const int slot=m_inventory_ptr->get_selected_index();
    const bool pressed=m_input_ptr->tick_mouse_button_pressed(1), down=m_input_ptr->tick_mouse_button_held(1);
    if(usable&&pressed&&(held==k_blank_survey_map||held==k_filled_survey_map)&&use_survey_map())return;
    if(usable && pressed && use_sign(eye,tick_action_front()))return;
    if(m_rail_carts.ridden()||m_row_boats.ridden()){
        m_shield_guard.reset();m_block_interaction_ptr->cancel_actions();return;
    }
    if(usable&&(pressed||m_input_ptr->tick_mouse_button_pressed(0))&&
       use_item_frame(eye,tick_action_front(),held,pressed,m_input_ptr->tick_mouse_button_pressed(0))){
        m_shield_guard.reset();m_block_interaction_ptr->cancel_actions();return;
    }
    if(usable&&(pressed||m_input_ptr->tick_mouse_button_pressed(0))&&
       use_armor_stand(eye,tick_action_front(),held,pressed,m_input_ptr->tick_mouse_button_pressed(0))){
        m_shield_guard.reset();m_block_interaction_ptr->cancel_actions();return;
    }
    if(usable&&(pressed||m_input_ptr->tick_mouse_button_pressed(0))&&
       use_row_boat(eye,tick_action_front(),held,pressed,m_input_ptr->tick_mouse_button_pressed(0))){
        m_shield_guard.reset();m_block_interaction_ptr->cancel_actions();return;
    }
    if(usable&&(pressed||m_input_ptr->tick_mouse_button_pressed(0))&&
       use_rail_cart(eye,tick_action_front(),held,pressed,m_input_ptr->tick_mouse_button_pressed(0))){
        m_shield_guard.reset();m_block_interaction_ptr->cancel_actions();return;
    }
    auto shield_hand=Shield_Guard::Hand::None;
    if(usable&&down){
        const auto& item=get_block_props(held);
        if(held==B::Banded_Shield)shield_hand=Shield_Guard::Hand::Main;
        else if(m_inventory_ptr->offhand().type==B::Banded_Shield&&
                (held==B::Air||(item.tool_type!=Tool_Type::None&&item.impulse_speed<=0.f&&item.impulse_speed_water<=0.f))&&
                !holding_projectile&&!drinking)
            shield_hand=Shield_Guard::Hand::Off;
    }
    m_shield_guard.update(shield_hand,slot);
    if(shield_hand!=Shield_Guard::Hand::None){
        m_block_interaction_ptr->cancel_actions();
        m_bow_charge=m_drink_progress=0.f;m_use_slot=-1;m_use_item=B::Air;
        return;
    }
    bool flask_targets_container=false;
    if(usable&&pressed&&(held==B::Empty_Flask||held==B::Water_Flask)){
        const auto hit=Raycast::cast(eye,tick_action_front(),5.f,*m_chunk_manager_ptr);
        if(hit.hit&&hit.block_type==Cauldron_Logic::block&&use_cauldron_at({hit.block_x,hit.block_y,hit.block_z},held)){
            m_block_interaction_ptr->cancel_actions();return;
        }
        flask_targets_container=hit.hit&&block_entity_type_for(hit.block_type)!=Block_Entity_Type::None&&
            !m_input_ptr->is_key_held(GLFW_KEY_LEFT_SHIFT)&&!m_input_ptr->is_key_held(GLFW_KEY_RIGHT_SHIFT);
    }
    if(usable&&pressed&&held==B::Empty_Flask&&!flask_targets_container){
        m_block_interaction_ptr->cancel_actions();
        try{
            if(fill_brewing_flask(eye,tick_action_front())){
                m_audio.play(Audio::Sound::Splash,eye,.48f,2,true);
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Brewing] Filled water flask");
            }
        }catch(const std::bad_alloc&){}
        return;
    }
    if(usable&&pressed&&held==B::Fishing_Rod){
        m_block_interaction_ptr->cancel_actions();
        use_fishing_rod(eye,m_fishing_line&&m_fishing_line->offhand()
                            ?Fishing_Line::offhand_slot:slot);
        return;
    }
    if(!usable||slot!=m_use_slot||held!=m_use_item){m_bow_charge=m_drink_progress=0.f;m_use_slot=-1;m_use_item=B::Air;}
    if(usable&&pressed&&(held==B::Bow||drinking)){m_use_slot=slot;m_use_item=held;}
    bool release_bow=false;float bow_power=0.f;
    if(held==B::Bow&&m_use_item==held){
        if(down)m_bow_charge=std::min(1.f,m_bow_charge+delta_time);
        else {bow_power=m_bow_charge;release_bow=bow_power>=.15f;m_bow_charge=0;m_use_item=B::Air;m_use_slot=-1;}
    }
    if(drinking&&m_use_item==held){
        if(!down){m_drink_progress=0;m_use_item=B::Air;m_use_slot=-1;}
        else if((m_drink_progress+=delta_time)>=(drinking_milk?Milk_Use::seconds:.8f)){
            m_drink_progress=0;m_use_item=B::Air;m_use_slot=-1;
            try {
                const bool committed=drinking_milk
                    ? Milk_Use::drink_bucket(*m_inventory_ptr,m_game_mode==Game_Mode::Survival,
                        [this]() noexcept {m_player_ptr->clear_consumable_effects();})
                    : consume_brew_potion(held,eye);
                if(committed){
                    m_audio.play(Audio::Sound::Swallow,{},.8f,2,true);
                    if(std::getenv("OPTICRAFT_CMDFILE"))
                        LOG_INFO(drinking_milk?"[Milk] Drank milk":"[Brewing] Drank "+get_block_props(held).name);
                }
            }catch(const std::bad_alloc&){}
        }
    }
    if(holding_projectile&&usable&&(held==B::Bow?release_bow:(!is_drinkable(held)&&pressed))){
        m_block_interaction_ptr->cancel_actions();
        if(m_tick.current_tick()<m_next_projectile_tick||(held==B::Rift_Crystal&&m_mobs.is_riding()))return;
        const bool survival=m_game_mode==Game_Mode::Survival;
        const float speed=held==B::Bow?30.f*bow_power:(held==B::Snowball||held==B::Egg)?18.f:held==B::Rift_Crystal?20.f:Config::potion_throw_speed;
        const auto front=tick_action_front();
        auto publish=[&](const Item_Stack& shot){
            return m_dropped_items_ptr->spawn_thrown(shot,eye,front*speed+glm::vec3(0,held==B::Bow?0.f:1.5f,0),
                false,held==B::Bow?std::max(1.f,6.f*bow_power):0.f);
        };
        const bool committed=held==B::Bow
            ?m_inventory_ptr->use_first_ammo_after_commit(B::Bow,B::Arrow,Arrow_Ammo::arrow,publish)
            :m_inventory_ptr->use_selected_after_commit(held,[&]{return publish(Item_Stack{held,1});});
        if(committed){
            m_next_projectile_tick=m_tick.current_tick()+(held==B::Bow?10:5);
            if(survival&&held==B::Bow&&m_inventory_ptr->damage_selected_tool(1))
                m_audio.play(Audio::Sound::ToolBreak,{},.8f,3,true);
            m_audio.play(Audio::Sound::Throw,eye,.8f,2);
        }
        return;
    }
    if(usable&&(held==B::Bow||drinking)&&(down||pressed)){m_block_interaction_ptr->cancel_actions();return;}
    if(usable&&pressed&&held==B::Wind_Capsule&&m_player_ptr->is_gliding()){
        if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_player_ptr->boost_airfoil();})){
            m_audio.play(Audio::Sound::Throw,eye,.5f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Airfoil] Boost");
        }
        m_block_interaction_ptr->cancel_actions();
        return;
    }
    m_block_interaction_ptr->set_place_block(m_inventory_ptr->get_selected_block());
    // Ближайшее животное на луче взгляда (логика — в Mobs_Update::aim).
    const float mob_distance = m_mobs.aim(eye,tick_action_front());
    const float villager_distance = m_world_settings.dimension == "overworld"
        ? m_villages.aim(eye,tick_action_front(),Config::player_attack_reach) : -1.0f;
    const bool village_target = villager_distance>=0 &&
        (mob_distance<0 || villager_distance<=mob_distance);
    const float entity_distance = village_target ? villager_distance : mob_distance;
    if(usable&&pressed&&!m_mobs.is_riding()&&m_mobs.has_held_leads()){
        const auto hit=Raycast::cast(eye,tick_action_front(),5.f,*m_chunk_manager_ptr);
        if(hit.hit&&(entity_distance<0.f||hit.distance<=entity_distance)&&get_block_props(hit.block_type).shape==Block_Shape::Fence&&
           inspect_block_at(hit.block_x,hit.block_y,hit.block_z)==hit.block_type&&
           m_mobs.use_lead_post({hit.block_x,hit.block_y,hit.block_z})){
            m_block_interaction_ptr->cancel_actions();
            m_audio.play(Audio::Sound::Cloth,glm::vec3(hit.block_x,hit.block_y,hit.block_z)+glm::vec3(.5f),.6f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Lead] Tied to fence");
            return;
        }
    }
    if(usable&&pressed&&use_liquid_bucket(eye,tick_action_front(),held,entity_distance)){
        m_block_interaction_ptr->cancel_actions();
        return;
    }

    bool unused_secondary_click=false;
    const bool offhand_fishing=usable&&pressed&&!m_mobs.is_riding()&&
        Fishing_Line::can_use_offhand(held,get_block_props(held).tool_type,m_inventory_ptr->offhand().type);
    { OC_ZONE("Gameplay::block interaction"); m_block_interaction_ptr->update(
        delta_time,
        eye,
        tick_action_front(),
        *m_input_ptr,
        *m_player_ptr,
        *m_chunk_manager_ptr,
        *m_renderer_ptr,
        *m_inventory_ptr,
        *m_dropped_items_ptr,
        entity_distance,
        [this](glm::ivec3 p){return assemble_guardian(p);},
        offhand_fishing?&unused_secondary_click:nullptr
    ); }
    // Publish mandatory secondary effects before unrelated player actions.
    if (!flush_broken_block_effects()) return;
    if(unused_secondary_click){
        m_block_interaction_ptr->cancel_actions();
        use_fishing_rod(eye,Fishing_Line::offhand_slot);
        return;
    }
    if(auto e=m_block_interaction_ptr->take_sound_event();e){
        m_falling_blocks.notify(e->position);
        if((e->placed||e->toggle)&&m_logic.has_echo_sensors())try{
            const auto world=make_chunk_world(*m_chunk_manager_ptr);
            if(e->placed)m_logic.notify_block_vibration(world,e->position,e->type,true);
            else{
                const auto meta=world.meta(e->position.x,e->position.y,e->position.z);
                const auto origin=e->position-glm::ivec3(0,get_block_props(e->type).shape==Block_Shape::Door&&(meta&8u)?1:0,0);
                m_logic.notify_gate_vibration(world,origin,(meta&Copper_Gates::open_bit)!=0);
            }
        }catch(const std::bad_alloc&){}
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
    if(m_block_interaction_ptr->take_food_consumed())m_audio.play(Audio::Sound::Swallow,glm::vec3(0),.7f,2,true);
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
    if (m_input_ptr->tick_mouse_button_pressed(1) && m_player_ptr->is_alive() && !m_spectator &&
        !m_block_interaction_ptr->is_entity_targeted()) {
        if (Portal_Ignition::is_ignition_item(portal_item)) {
            const Raycast_Hit hit = Raycast::cast(eye, tick_action_front(), 6.0f,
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
            if ((portal_lit || fire_lit) && m_game_mode == Game_Mode::Survival)
                m_inventory_ptr->damage_selected_tool(1);
            if(portal_lit||fire_lit)m_audio.play(portal_lit?Audio::Sound::Portal:Audio::Sound::Ignite,glm::vec3(hit.place_x,hit.place_y,hit.place_z)+glm::vec3(.5f),.8f,3);
        } else if (portal_item == Block_Types::Eye_Of_Ender) {
            const Raycast_Hit hit = Raycast::cast(eye, tick_action_front(), 6.0f,
                                                 *m_chunk_manager_ptr);
            if (hit.hit && hit.block_type == Block_Types::End_Portal_Frame &&
                m_inventory_ptr->use_selected_after_commit(portal_item,[&]{
                    return insert_ender_eye(glm::ivec3(hit.block_x, hit.block_y, hit.block_z));
                })) {
                m_audio.play(Audio::Sound::Portal,glm::vec3(hit.block_x,hit.block_y,hit.block_z),.7f,3);
            }
        }
    }

    // Spawn eggs work on the targeted ground/adjacent block, without placing an item block.
    const Block_Types held_egg = m_inventory_ptr->get_selected_block();
    const bool holding_egg = Mobs_Update::is_spawn_egg(held_egg);
    if (holding_egg && m_input_ptr->tick_mouse_button_pressed(1) && usable) {
        const glm::vec3 front = tick_action_front();
        const Raycast_Hit hit = Raycast::cast(eye, front, 6.0f, *m_chunk_manager_ptr);
        const glm::vec3 location = hit.hit
            ? glm::vec3(static_cast<float>(hit.place_x) + .5f, static_cast<float>(hit.place_y),
                        static_cast<float>(hit.place_z) + .5f)
            : eye + front * 3.0f;
        const glm::ivec3 cell = glm::ivec3(glm::floor(location));
        const auto clear_resident=[&](int y){
            if(y<Config::world_min_y || y>Config::world_max_y) return false;
            const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(cell.x,y,cell.z);
            return m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z) &&
                !get_block_props(m_chunk_manager_ptr->get_block_world(cell.x,y,cell.z)).is_solid;
        };
        if (!clear_resident(cell.y) || !clear_resident(cell.y+1)) {
            push_chat_message("Spawn egg: aim at a loaded space with room for the mob.");
        } else if (m_inventory_ptr->use_selected_after_commit(held_egg,[&]{
                return m_mobs.spawn_from_egg(held_egg, location, *m_chunk_manager_ptr);
            })) {
            m_audio.play(Audio::Sound::Enchant,location,.65f,2);
            push_chat_message("Spawned: " + get_block_props(held_egg).name);
        }
    }

    handle_tool_impulse(delta_time);

    // Взаимодействие с животными: кормление, посадка, удар. Логика — в Mobs_Update::interact. /
    Mob_Interact_Input mob_input;
    mob_input.delta_time = delta_time;
    mob_input.eye = eye;
    mob_input.look_dir = tick_action_front();
    mob_input.block_targets_entity = m_block_interaction_ptr->is_entity_targeted();
    mob_input.right_click = m_input_ptr->tick_mouse_button_pressed(1) && !holding_projectile && !holding_egg && !Portal_Ignition::is_ignition_item(portal_item) && portal_item!=Block_Types::Eye_Of_Ender;
    mob_input.left_click = m_input_ptr->tick_mouse_button_pressed(0) && m_tick.current_tick() >= m_player_next_attack_tick;
    mob_input.survival = m_game_mode == Game_Mode::Survival;
    mob_input.held_block = m_inventory_ptr->get_selected_block();
    mob_input.held_stack = mob_input.held_block==Block_Types::Mob_Name_Tag
        ? m_inventory_ptr->get_hotbar_slot(static_cast<size_t>(m_inventory_ptr->get_selected_index()))
        : m_inventory_ptr->get_selected_stack();
    mob_input.inventory = m_inventory_ptr.get();
    mob_input.player = mob_view();
    mob_input.blocked = mob_blocked_fn();
    mob_input.chat = [this](const std::string& text) { push_chat_message(text); };
    if (mob_input.left_click && mob_input.block_targets_entity && entity_distance >= 0) {
        const auto& props = get_block_props(mob_input.held_block);
        const double seconds = village_target ? 0.55 :
            (mob_input.survival && props.attack_damage > 0 && props.attack_cooldown >= 0 ? props.attack_cooldown : Config::player_attack_cooldown);
        if(village_target)m_audio.play(Audio::Sound::Hit,eye+tick_action_front()*entity_distance,.65f,3);
        m_player_next_attack_tick = m_tick.current_tick() + std::max(1u, Tick::cooldown_ticks(seconds));
    }
    if(village_target && mob_input.block_targets_entity) {
        std::string feedback;
        const bool was_trading = m_villages.trade_open();
        const bool used=m_villages.interact(mob_input.right_click,mob_input.left_click,
            mob_input.player.position,mob_input.held_stack,mob_input.survival,feedback);
        if (!was_trading && m_villages.trade_open()) m_ui_actions.reset_session();
        if(used) {
            m_block_interaction_ptr->cancel_actions();
            if(!feedback.empty())push_chat_message(feedback);
        }
    } else apply_mob_result(m_mobs.interact(mob_input,*m_dropped_items_ptr));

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
            if(entity->type==Block_Entity_Type::Expedition_Beacon){
                const int tier=m_chunk_manager_ptr->expedition_beacon_level(pos);
                if(!tier){push_chat_message("Маяку нужна полная пирамида и открытое небо.");return;}
                const auto meta=m_chunk_manager_ptr->get_block_meta_world(pos.x,pos.y,pos.z);
                unsigned focus=Beacon_Logic::focus(meta,tier);
                const auto held=m_inventory_ptr->get_selected_block();
                if(Beacon_Logic::selectable(tier)>1&&
                   (held==B::Iron_Ingot||held==B::Gold_Ingot||held==B::Copper_Ingot)){
                    const auto next=(focus+1u)%unsigned(Beacon_Logic::selectable(tier));
                    if(m_inventory_ptr->use_selected_after_commit(held,[&]{
                           return m_chunk_manager_ptr->set_block_meta_world(pos.x,pos.y,pos.z,uint8_t(next));
                       })){
                        focus=next;m_audio.play(Audio::Sound::Enchant,glm::vec3(pos)+glm::vec3(.5f),.65f,2);
                        if(std::getenv("OPTICRAFT_CMDFILE")) LOG_INFO("[Beacon] Focus "+std::to_string(focus));
                    }
                }
                push_chat_message("Маяк "+std::to_string(tier)+" / "+std::to_string(Beacon_Logic::range(tier))+
                    " блоков: "+effect_name(Beacon_Logic::choices[focus]));
                return;
            }
            if(entity->type==Block_Entity_Type::Record_Player){
                try{
                    const bool eject=entity->slots.size()==1&&!entity->slots[0].is_empty();
                    const bool done=Record_Player::interact(*entity,m_inventory_ptr->get_selected_stack(),
                        [&](Block_Types type,auto commit){return m_inventory_ptr->use_selected_after_commit(type,commit);},
                        [&](const Item_Stack& disc){return m_inventory_ptr->try_add_stack_exact(disc);});
                    if(done){
                        bool audible=false;
                        if(eject){
                            if(m_active_record&&*m_active_record==pos){m_audio.stopRecord();m_active_record.reset();}
                        }else{
                            const int track=Record_Player::track(entity->slots[0].type);
                            if(track>=0&&m_audio.playRecord(unsigned(track),glm::vec3(pos)+glm::vec3(.5f))){
                                m_active_record=pos;audible=true;
                            }
                            push_chat_message(get_block_props(entity->slots[0].type).name);
                        }
                        if(std::getenv("OPTICRAFT_CMDFILE")) LOG_INFO(eject?"[Record] Ejected":audible?"[Record] Playing":"[Record] Inserted without audio");
                    }
                }catch(const std::bad_alloc&){}
                return;
            }
            m_inventory_ptr->retry_container_return();
            if(!recover_detached_container_cursor()||m_inventory_ptr->has_pending_container_return()) {push_chat_message("Free inventory space or recover the previous cursor in inventory first.");return;}
            m_block_interaction_ptr->cancel_actions();
            m_ui_actions.reset_session();
            auto anchor=pos;
            auto* partner=m_chunk_manager_ptr->get_paired_block_entity(pos.x,pos.y,pos.z);
            if(shared_chest_entity(entity->type)&&partner&&partner->type==entity->type&&
               partner->paired_dx==-entity->paired_dx&&partner->paired_dz==-entity->paired_dz){
                const auto other=pos+glm::ivec3(entity->paired_dx,0,entity->paired_dz);
                // Верхние три ряда принадлежат одной и той же половине,
                // независимо от того, по какой половине нажал игрок.
                if(Hopper::paired_partner_first(m_chunk_manager_ptr->get_block_meta_world(pos.x,pos.y,pos.z),
                                                m_chunk_manager_ptr->get_block_meta_world(other.x,other.y,other.z),
                                                entity->paired_dx,entity->paired_dz)){
                    anchor=other;
                    std::swap(entity,partner);
                }
            }
            m_container_session.open(*entity);
            m_open_container_pos=anchor;
            m_open_container_paired=partner;
            m_open_world_container=true;
            m_open_container_peer_pos=partner?
                std::optional{anchor+glm::ivec3(entity->paired_dx,0,entity->paired_dz)}:std::nullopt;
            if(entity->type==Block_Entity_Type::Signal_Chest&&!m_spectator){
                const auto peer=partner&&partner->type==entity->type?
                    std::optional{anchor+glm::ivec3(entity->paired_dx,0,entity->paired_dz)}:std::nullopt;
                m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),anchor,peer);
            }
            m_audio.play((entity->type==Block_Entity_Type::Chest||entity->type==Block_Entity_Type::Signal_Chest)?Audio::Sound::Chest:Audio::Sound::Click,glm::vec3(pos)+glm::vec3(.5f),.75f,2);
        }
    }
}

bool Game::flush_broken_block_effects() noexcept {
    if (!m_block_interaction_ptr) return true;
    return m_block_interaction_ptr->resume_broken_blocks(
        [this](Broken_Block_Event& event){return handle_broken_block(event);});
}

bool Game::handle_broken_block(Broken_Block_Event& event) {
    auto& chunks=*m_chunk_manager_ptr;
    auto resident=[&](glm::ivec3 p){
        if(p.y<Config::world_min_y||p.y>Config::world_max_y)return false;
        const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
        return chunks.is_chunk_loaded(c.x,c.y,c.z);
    };
    auto type_at=[&](glm::ivec3 p){return chunks.get_block_world(p.x,p.y,p.z);};
    const auto check_or_defer=[&](int index){
        const auto result=check_broken_neighbor(event.position,index,event.allow_drops);
        if(result==Deferred_Break_Effects::Result::Done)return true;
        if(result==Deferred_Break_Effects::Result::Waiting)
            return m_deferred_break_effects.admit(event.position,index,event.allow_drops);
        return false;
    };
    return Broken_Block_Effects::resume(event.effects_cursor,[&](unsigned phase){
        if(phase==0)return m_falling_blocks.try_notify(event.position)&&check_or_defer(6);
        if(phase==1){
            if(event.type==Block_Types::Dynamite &&
                (!resident(event.position)||type_at(event.position)!=Block_Types::Dynamite))m_tnt.cancel(event.position);
            if(event.type==Block_Types::Tension_Thread&&!event.disarmed_tension)
                m_logic.notify_tripwire_cut(make_chunk_world(chunks),event.position,event.previous_meta);
            return true;
        }
        if(phase==2){
            // Do not erase a newly planted replacement if another subsystem
            // reused this cell while a notification was pending.
            const auto current=resident(event.position)?type_at(event.position):Block_Types::Air;
            if(Crop_Manager::is_crop_block(event.type)&&m_crops_ptr&&!Crop_Manager::is_crop_block(current))m_crops_ptr->remove(event.position);
            if(Sapling_Manager::is_sapling(event.type)&&m_saplings_ptr&&!Sapling_Manager::is_sapling(current))m_saplings_ptr->remove(event.position);
            return true;
        }
        if(phase==3){
            if(event.allow_drops&&!Crop_Manager::is_crop_block(event.type)&&get_block_props(event.type).is_solid)
                award_advancement(Advancements::Id::Mine);
            // The primary player break is a vibration. Secondary furniture
            // halves, commands and generation do not generate this event.
            if(event.play_sound&&m_logic.has_echo_sensors())try{
                const auto world=make_chunk_world(chunks);
                m_logic.notify_block_vibration(world,event.position,event.type,false);
            }catch(const std::bad_alloc&){}
            // Audio is cosmetic; it must never prevent mandatory cleanup or
            // replay a partially played sound on retry.
            try { if(event.play_sound&&m_audio.available()){const auto p=glm::vec3(event.position)+glm::vec3(.5f);m_audio.play(audio_material(event.type),p,.95f,2);m_audio.play(Audio::Sound::BlockCrack,p,.28f,1);} }catch(...){}
            return true;
        }
        if(Crop_Manager::is_crop_block(event.type))return true; // preserve crop route
        return check_or_defer(int(phase)-4);
    });
}

Deferred_Break_Effects::Result Game::check_broken_neighbor(glm::ivec3 origin,int index,bool allow_drops) {
    using Result=Deferred_Break_Effects::Result;
    static const glm::ivec3 dirs[6]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    auto& chunks=*m_chunk_manager_ptr;
    auto in_world=[](glm::ivec3 p){return p.y>=Config::world_min_y&&p.y<=Config::world_max_y;};
    auto resident=[&](glm::ivec3 p){
        if(!in_world(p))return false;
        const auto c=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
        return chunks.is_chunk_loaded(c.x,c.y,c.z);
    };
    auto type_at=[&](glm::ivec3 p){return chunks.get_block_world(p.x,p.y,p.z);};
    const auto node=origin+(index==6?glm::ivec3(0,1,0):dirs[index]);
    if(!in_world(node))return Result::Done;
    if(!resident(node))return Result::Waiting;
    const auto type=type_at(node);
    if(index==6){
        if(type==Block_Types::Cake){
            if(!resident(origin))return Result::Waiting;
            if(get_block_props(type_at(origin)).is_solid)return Result::Done;
            return chunks.set_plant_block_world(node,Block_Types::Air,0)?Result::Done:Result::Retry;
        }
        // Keep the wake-up until the directly dependent granular cell actually
        // settles, not merely until its position was accepted by the physics queue.
        if(!Falling_Blocks::granular(type))return Result::Done;
        if(!resident(origin))return Result::Waiting;
        if(!Falling_Blocks::replaceable(type_at(origin)))return Result::Done;
        return m_falling_blocks.try_notify(origin)?Result::Waiting:Result::Retry;
    }
    const bool torch=type==Block_Types::Torch;
    if(!torch&&!Logic_Manager::is_node(type))return Result::Done;
    const auto meta=chunks.get_block_meta_world(node.x,node.y,node.z);
    const auto support=torch?node+Torch_Mount::support(meta,false):Logic_Manager::support_of(node,type,meta);
    // Never detach an unrelated component based on an old neighbouring edit.
    if(support!=origin)return Result::Done;
    if(in_world(support)&&!resident(support))return Result::Waiting;
    if(torch){
        const auto& props=get_block_props(type_at(support));
        if(props.is_solid&&props.shape==Block_Shape::None)return Result::Done;
    }else{
        const auto world=make_chunk_world(chunks);
        if(Logic_Manager::has_support_for(world,node,type,meta))return Result::Done;
    }
    const bool removed=Broken_Block_Effects::remove_mount(allow_drops,
        [&](std::function<void()>& publish){return m_dropped_items_ptr->prepare_piston_drops({{node,Logic_Manager::item_of(type)}},publish);},
        [&]{return m_falling_blocks.try_notify(node);},
        [&]{return chunks.set_plant_block_world(node,Block_Types::Air,0);});
    return removed?Result::Done:Result::Retry;
}

void Game::retry_deferred_break_effects() noexcept {
    if(!m_chunk_manager_ptr||!m_dropped_items_ptr)return;
    m_deferred_break_effects.retry([this](glm::ivec3 origin,int index,bool drops){
        return check_broken_neighbor(origin,index,drops);
    });
}

// Инструмент с "impulse_speed" в blocks.json: ПКМ разгоняет игрока в сторону взгляда и тратит прочность.
void Game::handle_tool_impulse(float delta_time) {
    if (!m_input_ptr->tick_mouse_button_pressed(1)) return;   // edge: только момент нажатия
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
    m_player_ptr->apply_impulse(tick_action_front(), speed);
    m_player_ptr->add_exhaustion(Config::exhaustion_attack);
    m_inventory_ptr->damage_selected_tool(1);
    m_audio.play(m_player_ptr->is_in_liquid()?Audio::Sound::Splash:Audio::Sound::Throw,glm::vec3(0),.8f,2,true);
}

void Game::render_gameplay(bool show_gameplay_hud, bool render_panels) {
    OC_ZONE("Game::render_gameplay");
    if (m_window_ptr->get_width() <= 0 || m_window_ptr->get_height() <= 0) {
        return;
    }
    // Do not reconstruct mutable player data from a different world/epoch.
    const auto render_frame = m_render_frame.acquire();
    if (!render_frame) return;
    const auto& frame_view = render_frame->game;
    if (!frame_view) return;
    const auto& player_frame = frame_view->player;
    if(render_panels) {
        const auto& ui=frame_view->ui;
        if((ui && (ui->panel || ui->chat.open)) || (frame_view->minimap && frame_view->minimap->panel)) show_gameplay_hud=false;
    }
    // Если включено сглаживание или зерно, мир рисуется в промежуточный буфер; до хотбара (он — поверх
    // постобработки) буфер сворачивается в кадр.
    const bool vulkan = m_window_ptr->is_vulkan();
    const bool scene_is_post_processed = !vulkan && m_renderer_ptr->begin_scene(m_window_ptr->get_width(),
                                                                     m_window_ptr->get_height());

    const auto& env = frame_view->environment;
    glm::vec3 sky_color = env.sky_color;
    const float vkDaylight=env.daylight;
    if(vulkan && env.overworld)sky_color*=glm::mix(0.37f,1.0f,vkDaylight);
    if (!vulkan) m_renderer_ptr->clear_screen(sky_color.r, sky_color.g, sky_color.b);

    const float aspect_ratio = static_cast<float>(m_window_ptr->get_width()) /
                               static_cast<float>(m_window_ptr->get_height());

    // Only rendering uses the interpolated pose. Input rays, physics and streaming
    // continue to use the real tick state. Mouse orientation remains per-frame.
    // Read one immutable frame handle: all pose fields belong to the same tick.
    // Model loading and graphics-resource shutdown still require owner isolation.
    // One immutable revision for all entity-related frame consumers. It remains
    // valid through this frame even if a newer simulation tick is published.
    const auto& entity_frame = render_frame->entities;
    const auto render_now=Game_Frame_View::Clock::now();
    const float entity_alpha=entity_frame?entity_frame->motion_alpha_at(render_now):1.f;
    const Player_Visual_Pose render_pose=frame_view->visual_pose_at(render_now);
    const glm::vec3 player_model_offset=render_pose.feet-frame_view->vector3(frame_view->visual_feet);
    const glm::vec3 camera_position=render_pose.eye();
    // Orientation and projection belong to the frontend, not the tick. Keep
    // the simulation's retained position, but use the latest mouse/viewport
    // state on every presented frame. Action rays still use tick input.
    const glm::vec3 camera_front=m_camera_ptr->get_front(),
                    camera_up=m_camera_ptr->get_up(), camera_right=m_camera_ptr->get_right();
    const auto view=glm::lookAt(camera_position,camera_position+camera_front,camera_up);
    const auto projection=m_camera_ptr->get_projection_matrix(aspect_ratio);
    // Both backends acquire retained world data; OpenGL receives immutable
    // mesh versions and Vulkan receives coordinate-only membership.
    const auto& world_frame = render_frame->world;
    static const std::vector<Renderable_Chunk> empty_world_residents;
    const auto& renderable = world_frame && world_frame->residents
        ? *world_frame->residents : empty_world_residents;
    // The Vulkan feed and all GPU evict callbacks have a single graphics owner.
    // The world-owner only posts invalidations; no feed mutation occurs inside
    // simulation/unload/reload callbacks. Apply reset before a new-world upload.
    const auto feed_revision=OptiCraft::Vulkan::drainVulkanFeedLifecycle(m_vulkan_feed_lifecycle, m_vulkan_chunk_feed);
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    // Only the graphics owner touches VulkanMinimap and resident stream state.
    if(vulkan && m_vulkan_game_mirror) {
        m_minimap_gpu_tiles.service([this](const Minimap_Gpu_Inbox::Key& key,Minimap_Gpu_Inbox::Cells& cells){
            return key.cave ? m_vulkan_game_mirror->minimapCaveTile(key.dimension,key.x,key.z,key.y,cells)
                            : m_vulkan_game_mirror->minimapTile(key.dimension,key.x,key.z,cells);
        });
    }
#endif
    // Real Game -> Vulkan chunk stream. No duplicate frustum query or CPU meshing.
    if (m_vulkan_chunk_feed.active()) {
        const glm::vec3 stream_eye(frame_view->logical_eye[0], frame_view->logical_eye[1], frame_view->logical_eye[2]);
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
            const auto capacity=m_vulkan_game_mirror->cpuMirrorCapacity();
            m_vulkan_chunk_feed.setTrackedBudget(capacity);
            m_prepared_capacity.store(capacity,std::memory_order_release);
            if(m_vulkan_game_mirror->pendingUploads()>=32)packets=0;
        }
#endif
        // The graphics owner never dereferences Chunk or Chunk_Manager here.
        // No prepared frame means no upload; next simulation tick will publish.
        const auto& chunk_source=render_frame->prepared;
        if(chunk_source && world_frame &&
           world_frame->vk_feed_revision==feed_revision &&
           chunk_source->feedRevision==feed_revision &&
           chunk_source->worldGeneration==world_frame->world_generation &&
           chunk_source->chunkSetEpoch==world_frame->chunk_set_epoch &&
           chunk_source->worldGeneration==m_vulkan_feed_lifecycle.generation())
            m_vulkan_chunk_feed.acceptPreparedFrame(*chunk_source,env.dimension_id,packets);
    }
    const auto heldBlock=static_cast<Block_Types>(player_frame.selected_block);
    const auto emission=Block_Registry::get_instance().get_properties(heldBlock).light_emission;
    std::array<float,4> heldLight{1.f,0.74f,0.43f,float(std::clamp(emission,0,15))};
    if(heldBlock==Block_Types::Sun_Stone)heldLight={1.f,0.91f,0.70f,heldLight[3]};
    const glm::vec4 objectHeldLight{heldLight[0],heldLight[1],heldLight[2],heldLight[3]};
    // Publish daylight and night vision once; both backends apply the same
    // sky scaling while the block channel stays independent of time.
    const float worldLightAmbient=terrain_ambient(
        env.ambient*(env.overworld?glm::mix(0.32f,1.0f,env.daylight):1.0f),player_frame.night_vision_floor);
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (m_vulkan_game_mirror) {
        m_vulkan_game_mirror->setWorld(projection * view,sky_color,camera_position,
            worldLightAmbient,
            Visual_Render_Distance::fog_end(env.visual_distance,frame_view->far_clip),
            env.overworld?env.sun_direction:glm::vec3(0.0f),heldLight);
        // Point lights are captured by the world owner, not probed from the
        // Chunk_Manager while Vulkan prepares a frame.
        static const std::vector<Chunk_Manager::Visual_Block_Light> empty_world_lights;
        const auto& nearby = world_frame ? world_frame->local_lights : empty_world_lights;
        std::array<OptiCraft::Vulkan::ScenePointLight,16> localLights{};
        const size_t lightCount=std::min(nearby.size(), localLights.size());
        for(size_t i=0;i<lightCount;++i){
            localLights[i].centerRadius=nearby[i].center_radius;
            localLights[i].colorIntensity=nearby[i].color_intensity;
        }
        m_vulkan_game_mirror->setSceneLights({localLights.data(),lightCount});
        constexpr float strengths[Config::vignette_level_count]={0.0f,0.17f,0.34f,0.55f};
        m_vulkan_game_mirror->setPostSettings(m_aa_mode,m_film_grain*Config::film_grain_max_amplitude);
        m_vulkan_game_mirror->setVignetteStrength(strengths[std::clamp(m_vignette_level,0,Config::vignette_level_count-1)]);
        if(env.overworld){
            m_vulkan_game_mirror->setSkyBodies(projection*view,camera_position,
                camera_right,camera_up,
                env.sun_direction,env.moon_direction,
                env.sun_darkness,env.moon_darkness,
                env.moon_illumination,
                float(frame_view->simulation_tick)*0.05f,
                env.daylight,
                env.cloudiness);
        }
        // Liquids animate even where there are no sun or moon draw calls.
        m_vulkan_game_mirror->setSceneTime(float(frame_view->simulation_tick)*.05f);
        m_vulkan_game_mirror->setFloraDistance(uint32_t(m_flora_distance));
        m_vulkan_game_mirror->setChunkFade(m_chunk_fade_seconds);
    }
#endif
    m_dropped_items_mesh.clear();
    // The copper overlay is a simulation-owned tick snapshot. No live
    // Logic_Manager or Chunk_Manager access is allowed during rendering.
    const uint64_t copper_tick=entity_frame?entity_frame->simulation_tick:0;
    const uint64_t copper_generation=entity_frame?entity_frame->world_generation:0;
    if(!m_copper_visual_tick || *m_copper_visual_tick!=copper_tick ||
       m_copper_visual_generation!=copper_generation) {
        m_copper_visual_tick=copper_tick;
        m_copper_visual_generation=copper_generation;
        m_copper_wire_visual.clear();
        if(entity_frame) {
            for(const auto& wire:entity_frame->copper_wires)
                Copper_Wire_Visual::append(m_copper_wire_visual,
                    glm::ivec3(wire.cell[0],wire.cell[1],wire.cell[2]),
                    wire.shape_meta,wire.signal);
        }
    }
    m_dropped_items_mesh.insert(m_dropped_items_mesh.end(),m_copper_wire_visual.begin(),m_copper_wire_visual.end());
    for(const auto& board:frame_view->sign_text)Sign_Text::append_ink(m_dropped_items_mesh,board,camera_position);
    for(const auto& line:frame_view->leads)Animal_Lead::append(m_dropped_items_mesh,line);
    for(const auto& cart:frame_view->rail_carts)Rail_Cart_Mesh::append(m_dropped_items_mesh,cart,entity_alpha);
    for(const auto& boat:frame_view->row_boats)Rail_Cart_Mesh::append(m_dropped_items_mesh,boat,entity_alpha,true);
    for(const auto& stand:frame_view->armor_stands)Armor_Stand_Mesh::append(m_dropped_items_mesh,stand);
    for(const auto& frame:frame_view->item_frames)Item_Frame_Mesh::append(m_dropped_items_mesh,frame);
    for(const auto& beacon:frame_view->active_beacons)Beacon_Mesh::append(m_dropped_items_mesh,beacon);
    const float particle_seconds=(float(frame_view->simulation_tick%120000u)+entity_alpha)*.05f;
    for(const auto& torch:frame_view->torch_flames)
        Torch_Particles::append(m_dropped_items_mesh,torch,camera_right,camera_up,particle_seconds);
    Effect_Particles effect_particles(m_dropped_items_mesh,view,float(frame_view->simulation_tick%120000u)*.05f);
    if (!vulkan) {

    if (!env.nether && !env.end) {
        m_renderer_ptr->draw_sky(
            camera_position,
            camera_right,
            camera_up,
            view,
            projection,
            env.sun_direction,
            env.moon_direction,
            env.moon_illumination,
            env.sun_darkness,
            env.moon_darkness,
            float(frame_view->simulation_tick) * 0.05f,
            env.daylight,
            env.cloudiness
        );
    }

    // Мобы рисуются между непрозрачным миром и водой (см. before_liquid в Renderer::render_chunks),
    // чтобы вода закрывала их, когда они под поверхностью.
    const auto draw_mobs = [this, &view, &projection,&effect_particles,&player_frame,&env,&entity_frame,&frame_view,&player_model_offset,&camera_position,&objectHeldLight,worldLightAmbient,entity_alpha]() {
        if (Shader* mob_shader = m_renderer_ptr->get_mob_shader()) {
            if(entity_frame) {
                for(const auto& draw:entity_frame->gl_mob_draws) {
                    Mob::render_gl_draw(draw,*mob_shader,view,projection,worldLightAmbient,nullptr,entity_alpha,camera_position,objectHeldLight);
                }
                for(const auto& emitter:entity_frame->mob_effects)
                    effect_particles.append(emitter.effects,emitter.feet,emitter.height,emitter.radius,emitter.cloud);
            }
            // Тело игрока: видно при взгляде вниз (голова скрыта, см. Player_Model).
            if (player_frame.show_body() && frame_view->player_model) {
                const auto transform=glm::translate(glm::mat4(1.f),player_model_offset)*frame_view->player_model->world.transform;
                Mob::render_gl_draw(frame_view->player_model->world,*mob_shader,view,projection,worldLightAmbient,&transform,1.f,camera_position,objectHeldLight);
            }
        }
    };
    m_renderer_ptr->render_chunks(renderable, world_frame ? world_frame->gl_cache_revision : 0, view, projection,
                                  worldLightAmbient, player_frame.spectator, draw_mobs,
                                  camera_position, sky_color,
                                  env.overworld?env.sun_direction:glm::vec3(0), true);

    // Выпавшие предметы: одна динамическая геометрия на все, тем же атласом, что и блоки.
    if (entity_frame)
        Dropped_Item_Manager::build_visual_mesh(m_dropped_items_mesh, entity_frame->dropped_items,entity_alpha);
    m_renderer_ptr->render_dropped_items(m_dropped_items_mesh,view,projection,
                    worldLightAmbient,camera_position,objectHeldLight);

    } // legacy GL world, entities and dropped-item passes
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (vulkan&&m_vulkan_game_mirror) {
        // Vulkan reads only completed immutable mob/village poses. The frame
        // collector is simulation-owned; no Mob, Village or Chunk is visited here.
        if(entity_frame) {
            for(const auto& source:entity_frame->mob_draws) {
                auto draw=source;  // retained immutable source survives future publications
                Mob::interpolate_vulkan_draw(draw,entity_alpha);
                draw.pose.options[2]=env.ambient; // current render lighting
                m_vulkan_game_mirror->submitEntity(std::move(draw));
            }
            for(const auto& emitter:entity_frame->mob_effects)
                effect_particles.append(emitter.effects,emitter.feet,emitter.height,emitter.radius,emitter.cloud);
        }
        if(player_frame.show_body() && frame_view->player_model && frame_view->player_model->vulkan_world.asset) {
            auto draw=frame_view->player_model->vulkan_world;
            // Column-major affine transform, matching the GL world translation.
            draw.pose.model[12]+=player_model_offset.x;
            draw.pose.model[13]+=player_model_offset.y;
            draw.pose.model[14]+=player_model_offset.z;
            draw.pose.options[2]=env.ambient;
            m_vulkan_game_mirror->submitEntity(std::move(draw));
        }
        if (entity_frame)
            Dropped_Item_Manager::build_visual_mesh(m_dropped_items_mesh,entity_frame->dropped_items,entity_alpha);
        m_vulkan_game_mirror->submitItems(m_dropped_items_mesh);
    }
#endif

    // Подводный фильтр рисуется ДО виньетки, чтобы затемнение краёв ложилось
    // поверх синевы, а не наоборот.
    if (entity_frame && entity_frame->camera_underwater) {
        m_hud_ptr->draw_underwater_overlay(m_window_ptr->get_width(), m_window_ptr->get_height());
    }

    m_hud_ptr->draw_vignette(m_window_ptr->get_width(), m_window_ptr->get_height());
    if(show_gameplay_hud&&player_frame.alive&&!player_frame.spectator&&player_frame.pumpkin_mask)
        m_hud_ptr->draw_pumpkin_mask(m_window_ptr->get_width(),m_window_ptr->get_height());

    if (show_gameplay_hud && frame_view->target.hit.hit) {
        const auto& hit = frame_view->target.hit;
        if (hit.has_box && get_block_props(hit.block_type).shape==Block_Shape::Door) {
            m_hud_ptr->draw_door_highlight({hit.block_x,hit.block_y,hit.block_z},
                                          hit.door_meta(),hit.door_joined(),view,projection);
        } else if (hit.has_box) {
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

    if(Player_Model::enabled&&show_gameplay_hud&&player_frame.alive&&!player_frame.spectator&&(player_frame.bow_charge>0.f||player_frame.drink_progress>0.f)){
        const auto item=static_cast<Block_Types>(player_frame.selected_block);
        if(item==static_cast<Block_Types>(player_frame.use_item)&&player_frame.selected_index==player_frame.use_slot)
            m_hud_ptr->draw_item_use(m_window_ptr->get_width(),m_window_ptr->get_height(),m_renderer_ptr->get_texture_atlas(),get_block_props(item).uv_icon,player_frame.bow_charge>0.f,player_frame.bow_charge>0.f?player_frame.bow_charge:player_frame.drink_progress);
    }
    if(show_gameplay_hud&&player_frame.alive&&!player_frame.spectator&&frame_view->guard_progress>0.f)
        m_hud_ptr->draw_raised_shield(m_window_ptr->get_width(),m_window_ptr->get_height(),
            m_renderer_ptr->get_texture_atlas(),get_block_props(Block_Types::Banded_Shield).uv_icon,
            frame_view->guard_offhand,frame_view->guard_progress);
    // Хотбар всегда на экране во время игры (как в Minecraft — виден и на паузе/инвентаре),
    // а не только когда show_gameplay_hud (это относится к прицелу/подсветке блока).
    {
        m_hud_ptr->draw_hotbar(
            m_window_ptr->get_width(),
            m_window_ptr->get_height(),
            m_renderer_ptr->get_texture_atlas(),
            frame_view->hotbar,
            player_frame.selected_index,
            player_frame.survival,
            frame_view->offhand,frame_view->guard_progress
        );
    }

    const auto& minimap=frame_view->minimap;
    if(minimap && minimap->panel) {
        const int w=m_window_ptr->get_width(),h=m_window_ptr->get_height();
        m_hud_ptr->draw_minimap_panel(w,h,*minimap->panel);
        if(render_panels){
            m_frame_input_targets.draft().minimap=std::shared_ptr<const Minimap_Panel_Input::Display>(minimap,&*minimap->panel);
            m_frame_input_targets.draft().minimap_generation=frame_view->minimap_panel_generation;
            m_frame_input_targets.draft().minimap_width=w;m_frame_input_targets.draft().minimap_height=h;
        }
    }
    if (show_gameplay_hud) {
        if(minimap && minimap->map) {
            if(!minimap->labels.empty()) m_hud_ptr->draw_waypoint_labels(m_window_ptr->get_width(),m_window_ptr->get_height(),projection*view,render_pose.feet,minimap->labels);
            m_hud_ptr->draw_minimap(m_window_ptr->get_width(),m_window_ptr->get_height(),*minimap->map);
        }
        if(entity_frame && entity_frame->mob_name_label && frame_view->player.alive){
            const auto& label=*entity_frame->mob_name_label;
            m_hud_ptr->draw_mob_name(m_window_ptr->get_width(),m_window_ptr->get_height(),projection*view,label.anchor,label.text);
        }
        const size_t boss_count = entity_frame ? entity_frame->boss_bars.size() : 0;
        for (size_t i=0; i<boss_count; ++i) {
            const auto& bar=entity_frame->boss_bars[i];
            m_hud_ptr->draw_boss_bar(m_window_ptr->get_width(),m_window_ptr->get_height(),
                                     bar.name,bar.health,bar.max_health,bar.state,static_cast<int>(i));
        }
        if(frame_view->guard_progress>0.f)
            m_hud_ptr->draw_action_progress(m_window_ptr->get_width(),m_window_ptr->get_height(),frame_view->guard_progress,
                glm::vec4(.56f,.81f,.94f,1.f));
        if(frame_view->fishing&& !frame_view->crypt_menu && frame_view->player.alive)
            m_hud_ptr->draw_fishing(m_window_ptr->get_width(),m_window_ptr->get_height(),projection*view,
                frame_view->fishing->bobber,frame_view->fishing->bite_fraction,frame_view->fishing->offhand);
        if(frame_view->crypt_tracker && !(frame_view->ui&&frame_view->ui->debug))
            m_hud_ptr->draw_crypt_tracker(m_window_ptr->get_width(),m_window_ptr->get_height(),*frame_view->crypt_tracker);
        m_hud_ptr->draw_crosshair(m_window_ptr->get_width(), m_window_ptr->get_height(),
                                  frame_view->target.hit.hit);
        m_hud_ptr->draw_effect_status(m_window_ptr->get_width(),m_window_ptr->get_height(),player_frame.effects());
        if(frame_view->target.copper_signal.has_value())
            m_hud_ptr->draw_copper_signal(m_window_ptr->get_width(),m_window_ptr->get_height(),frame_view->target.copper_signal);
        if(player_frame.bow_charge>0.f||player_frame.drink_progress>0.f)m_hud_ptr->draw_action_progress(m_window_ptr->get_width(),m_window_ptr->get_height(),player_frame.bow_charge>0.f?player_frame.bow_charge:player_frame.drink_progress,glm::vec4(.35f,.75f,.95f,1.f));
        // Сердца и ножки — только в Survival (в Creative игрок неуязвим и не голодает).
        if (player_frame.survival) {
            m_hud_ptr->draw_experience(m_window_ptr->get_width(),m_window_ptr->get_height(),
                player_frame.xp_level,player_frame.xp_progress);
            m_hud_ptr->draw_player_status(
                m_window_ptr->get_width(),
                m_window_ptr->get_height(),
                player_frame.health,
                player_frame.max_health,
                player_frame.absorption,
                player_frame.food,
                player_frame.max_food,
                player_frame.air,
                player_frame.max_air
            );
            // Полоска под прицелом: прогресс ломания блока (жёлтая) или поедания (зелёная).
            const float eat_progress = frame_view->target.eat_progress;
            const float break_progress = frame_view->target.break_progress;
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
    if(frame_view->ui) {
        const auto& chat=frame_view->ui->chat;
        m_hud_ptr->draw_chat_overlay(m_window_ptr->get_width(),m_window_ptr->get_height(),chat.lines,chat.input,chat.open,
            std::fmod(static_cast<float>(glfwGetTime()),1.0f)<0.5f,
            show_gameplay_hud&&player_frame.survival&&player_frame.absorption>0);
    }
    if (frame_view->ui && frame_view->ui->debug) {
        Hud_Debug_Stats stats=*frame_view->ui->debug;
        stats.fps = m_current_fps;
        stats.frame_time_ms = m_last_raw_frame_ms;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        if(is_vulkan_renderer() && m_vulkan_game_mirror){
            stats.vulkan_gpu_world=true;
            stats.frame_time_ms=m_current_fps>0.0f?1000.0f/m_current_fps:0.0f;
            stats.gpu_mesh_pending=m_vulkan_game_mirror->pendingMeshes();
            stats.gpu_generation_pending=m_vulkan_game_mirror->ownedGenerationPending();
            stats.cpu_render_radius=env.cpu_radius;
            stats.visual_render_radius=env.visual_distance;
        }
#endif
        stats.process_rss_mib = process_rss_mib();
        stats.chunks_rendered = m_renderer_ptr->get_last_rendered_chunk_count();
        stats.triangles_rendered = m_renderer_ptr->get_last_rendered_triangle_count();
        stats.sections_rendered = m_renderer_ptr->get_last_rendered_section_count();
        stats.sections_culled = m_renderer_ptr->get_last_culled_section_count();
        stats.sections_occluded = m_renderer_ptr->get_last_occluded_section_count();
        if (stats.extended) {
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
        }

        m_hud_ptr->draw_debug_overlay(m_window_ptr->get_width(), m_window_ptr->get_height(), stats);
    }

    if(render_panels && frame_view->crypt_menu) {
        const auto size=get_window_size();
        m_hud_ptr->draw_crypt_menu(size.x,size.y,*frame_view->crypt_menu,get_cursor_position(),m_renderer_ptr->get_texture_atlas());
        auto& target=m_frame_input_targets.draft();
        target.expedition=frame_view->crypt_menu;
        target.expedition_generation=frame_view->crypt_menu_generation;
        target.expedition_width=size.x;target.expedition_height=size.y;
    }

    static int frame_counter = 0;
    if (++frame_counter % 60 == 0) {
        log_stats(frame_view->logical_feet,frame_view->chunks_loaded);
    }
    if(render_panels && frame_view->ui && frame_view->ui->panel) {
        if(frame_view->ui->panel->kind==Game_Panel_Frame::Kind::Inventory) draw_inventory_overlay(*frame_view);
        else draw_container_overlay(*frame_view);
    }
}

// ============================================================================
//  Изометрический снимок мира (F7)
// ============================================================================
bool Game::start_iso_capture() {
    if (m_window_ptr && m_window_ptr->is_vulkan()) return false; // capture pipeline is GL-only
    if (!park_for_frontend_overlay()) return false;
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

void Game::log_stats(const std::array<float,3>& player_position, std::size_t chunks_loaded) {
    std::cout << "\n=== Stats ===\n";
    std::cout << "Chunks loaded: " << chunks_loaded << "\n";
    std::cout << "Chunks rendered: " << m_renderer_ptr->get_last_rendered_chunk_count() << "\n";
    std::cout << "Player pos: "
              << static_cast<int>(player_position[0]) << ", "
              << static_cast<int>(player_position[1]) << ", "
              << static_cast<int>(player_position[2]) << "\n";
    std::cout << "=============\n\n";
}

void Game::switch_to_opengl() {
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (!m_vulkan_game_mirror) return;
    if (!park_simulation_for_lifecycle()) throw std::runtime_error("Unsafe backend switch after simulation failure");
    m_render_frame.invalidate();
    m_entity_frame.invalidate();
    m_minimap_gpu_tiles.reset();
    if(m_hud_ptr)m_hud_ptr->set_ui_sink({});
    set_vulkan_chunk_sink({},{});
    if(m_vulkan_game_mirror)dispatch_vulkan_lifecycle([this]{m_vulkan_game_mirror->detachWorld(true);});
    if(m_chunk_manager_ptr){
        m_chunk_manager_ptr->drain_gpu_generation_stop();
        m_chunk_manager_ptr->drain_gpu_claim_publications(true);
        m_chunk_manager_ptr->drain_deferred_gpu_claim_cancels(true);
        m_chunk_manager_ptr->drain_gpu_chunk_promotion_cancels();
        m_chunk_manager_ptr->drain_gpu_promotion_requests(true);
        m_chunk_manager_ptr->drain_gpu_promotion_commits(true);
        m_chunk_manager_ptr->drain_gpu_persistence_regions(true);
        m_chunk_manager_ptr->drain_retired_gpu_chunk_releases(true);
    }
    if(m_chunk_manager_ptr)m_chunk_manager_ptr->set_vulkan_worldgen(nullptr);
    // VulkanGameMirror's destructor waits for the device and destroys GPU
    // resources: it must also run on the graphics owner, not the sim thread.
    dispatch_vulkan_lifecycle([this]{m_vulkan_game_mirror.reset();});
    if(m_chunk_manager_ptr)m_chunk_manager_ptr->recover_detached_gpu_claims();
    m_window_ptr->select_vulkan(false);
    if (m_chunk_manager_ptr) m_chunk_manager_ptr->set_vulkan_primary(false);
    m_input_ptr->rebind_window(m_window_ptr->get_glfw_ptr());
    // The exception handler renders immediately after switching backends.
    // Publish an OpenGL-compatible bundle while the world is still parked;
    // old Vulkan-only geometry/poses must not be submitted to the GL renderer.
    if (m_chunk_manager_ptr && m_player_ptr && m_camera_ptr) {
        const auto view=Gameplay_Step_View::capture(*m_camera_ptr,*m_window_ptr);
        publish_frame_view(view);
        publish_world_frame(view);
        commit_render_frame(false);
    }
#endif
}

void Game::shutdown() {
    if (m_is_shutdown) {
        return;
    }
    // Stop and join before audio, world, or graphics resources can disappear.
    // Keep the GPU executor available while the last simulation step drains.
    LOG_INFO("Shutdown: draining simulation");
    const bool simulation_healthy = stop_simulation_for_shutdown();
    m_is_shutdown = true;

    LOG_INFO("Shutting down...");
    m_audio.shutdown();
    m_is_running = false;
    LOG_INFO("Shutdown: confirming world checkpoint");
    const bool shutdown_saved = simulation_healthy && save_world();
    m_world_checkpoint.wait_background(); // also drain when simulation failed and save_world was skipped
    m_diagnostic_wal.reset();
    if (!shutdown_saved) LOG_ERROR("Shutdown: world checkpoint not confirmed; last published checkpoint retained");
    m_minimap_gpu_tiles.reset();
    m_minimap.reset();
    if (m_input_ptr) save_options();

#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    // Detach callbacks BEFORE releasing GPU buffers or the window.
    if (m_hud_ptr) m_hud_ptr->set_ui_sink({});
    set_vulkan_chunk_sink({}, {});
    if(m_vulkan_game_mirror && m_chunk_manager_ptr)
        dispatch_vulkan_lifecycle([this]{m_vulkan_game_mirror->detachWorld();});
    if(m_chunk_manager_ptr){
        m_chunk_manager_ptr->drain_gpu_generation_stop();
        m_chunk_manager_ptr->drain_gpu_claim_publications(true);
        m_chunk_manager_ptr->drain_deferred_gpu_claim_cancels(true);
        m_chunk_manager_ptr->drain_gpu_chunk_promotion_cancels();
        m_chunk_manager_ptr->drain_gpu_promotion_requests(true);
        m_chunk_manager_ptr->drain_gpu_promotion_commits(true);
        m_chunk_manager_ptr->drain_gpu_persistence_regions(true);
        m_chunk_manager_ptr->drain_retired_gpu_chunk_releases(true);
    }
    if(m_chunk_manager_ptr)m_chunk_manager_ptr->set_vulkan_worldgen(nullptr);
    // VulkanGameMirror's destructor waits for the device and destroys GPU
    // resources: it must also run on the graphics owner, not the sim thread.
    if(m_vulkan_game_mirror)dispatch_vulkan_lifecycle([this]{m_vulkan_game_mirror.reset();});
#endif
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    m_vulkan_graphics_world.stop();
#endif
    LOG_INFO("Shutdown: releasing gameplay resources");
    m_application_ptr.reset();
    // Retire GL draw handles while the context and model cache are still alive.
    m_render_frame.invalidate();
    m_frame_view.invalidate();
    m_player_model.reset();
    m_entity_frame.invalidate();
        m_villages.clear();
        m_pending_portal_companions = {};
        m_mobs.shutdown();  // мобы держат GL-ресурсы: очищаются до GL-контекста (см. Mobs_Update.h)
    m_hud_ptr.reset();
    m_block_interaction_ptr.reset();
    m_chunk_manager_ptr.reset();
    if (!m_world_dir.empty()) {
        Region_File::forget_under(m_world_checkpoint.working());
        if (shutdown_saved) m_world_checkpoint.retire_work();
        m_world_checkpoint.close();
    }
    LOG_INFO("Shutdown: releasing renderer resources");
    m_renderer_ptr.reset();
    m_world_generator.reset();
    Atlas_Registry::get_instance().clear();
    m_player_ptr.reset();
    m_camera_ptr.reset();
    m_input_ptr.reset();
    Mob::release_gl_armor();
    Mob_Model::close_gl_owner();
    LOG_INFO("Shutdown: closing graphics context");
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
    if(m_rail_carts.ridden())dismount_rail_cart(true);
    if(m_row_boats.ridden())dismount_row_boat(false);
    m_shield_guard.reset();
    const bool survival = mode == Game_Mode::Survival;
    m_game_mode = mode;
    if(!survival && !spectator) {
        m_crypts.use_creative();
        if(m_crypt_search)m_crypt_search->survival=false;
    }
    m_spectator = !survival && spectator;   // наблюдатель — это Creative с полётом сквозь блоки
    if(m_spectator&&m_chunk_manager_ptr&&m_container_session.get_type()==Block_Entity_Type::Signal_Chest){
        m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),std::nullopt);
        close_container();
    }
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
    m_chat_presentation.update_frontend(0.f,true,m_chat_input);
    // Игрок стоит на паузе вместе со всем миром (см. State_Playing::update), но последний
    // ввод движения мог остаться "зажатым" — гасим, чтобы после закрытия чата он не побежал.
    // No frontend mutation of Player here. update_gameplay() disables queued
    // input, and tick_player_physics() applies a neutral movement value at the
    // next simulation boundary. Chat can remain open while the world is paused.
    set_gameplay_input_active(false);
}

void Game::close_chat() {
    if (!m_chat_open) return;
    m_chat_open = false;
    m_chat_input.clear();
    m_chat_history_index = -1;
    m_chat_presentation.update_frontend(0.f,false,m_chat_input);
    set_gameplay_input_active(true);
}

void Game::push_chat_message(const std::string& text, bool is_error) {
    m_chat_presentation.push(text,is_error);
}

void Game::update_chat(float delta_time) {
    if (!m_chat_open) {m_chat_presentation.update_frontend(delta_time,false,m_chat_input);return;}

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
    m_chat_presentation.update_frontend(delta_time,true,m_chat_input);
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
    // Frontend never reads the scheduler or executes a world command.
    // /tick is a scheduler control, drained by the owner before its next step.
    const auto result=post_simulation_command(line,command=="tick");
    if (result != Simulation_Command_Inbox::Post_Result::Accepted) {
        push_chat_message(result == Simulation_Command_Inbox::Post_Result::Queue_Full
            ? "Command queue full; command not executed"
            : result == Simulation_Command_Inbox::Post_Result::Too_Long
                ? "Command too long; command not executed"
                : "World changed; command not executed", true);
    }
}

void Game::process_tick_controls() {
    for(const auto& command:m_simulation_commands.take_controls()) {
        if(!m_simulation_commands.is_current(command.generation)) break;
        execute_owned_command(command.line);
    }
}

void Game::execute_owned_command(const std::string& line) {
    std::string reply;
    const bool ok = execute_command(*this, line, reply);
    if (!reply.empty()) push_chat_message(reply, !ok);
    LOG_INFO("[command] /" + line + " -> " + (ok ? "ok: " : "FAILED: ") + reply);
}

// ============================================================================
//  API команд
// ============================================================================

void Game::teleport_player(const glm::vec3& pos) {
    if(m_rail_carts.ridden())dismount_rail_cart(false);
    if(m_row_boats.ridden())dismount_row_boat(false);
    m_shield_guard.reset();
    m_fishing_line.reset();
    m_expedition.break_continuity();
    if(m_mobs.is_riding())apply_mob_result(m_mobs.dismount(false,mob_view(),Mob_Blocked_Fn{}));
    reset_audio_world();
    m_player_ptr->set_position(pos);
    reset_player_interpolation();
    m_player_ptr->reset_velocity();
    m_player_ptr->reset_fall_tracking(); // иначе телепорт вниз засчитался бы как падение
    if (!simulation_owns_view()) m_camera_ptr->set_position(pos + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f));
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

void Game::tick_expedition() {
    // At 20 TPS two matching observations are separated by half a second.
    // Chunk generation state is observed, never advanced by the journal.
    if (m_tick.current_tick()%10!=0 || !m_expedition.available()) return;
    if (!m_player_ptr || !m_chunk_manager_ptr || !m_world_generator ||
        m_spectator || m_player_ptr->get_health()<=0 ||
        m_dimension_transition.pending()) {
        m_expedition.break_continuity();return;
    }
    const auto p=m_player_ptr->get_position();
    if (!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||
        glm::any(glm::greaterThan(glm::abs(p),glm::vec3(Expedition_Journal::max_coordinate)))) {
        m_expedition.break_continuity();return;
    }
    const glm::ivec3 b(glm::floor(p));
    const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(b.x,b.y,b.z);
    if(!m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z)) {
        m_expedition.break_continuity();return;
    }
    const auto& dim=get_dimension_info(m_world_generator->get_dimension_id());
    std::string named;
    std::string_view place;
    if(dim.terrain==Terrain_Mode::Noise) {
        const auto id=m_world_generator->try_biome_id(b.x,b.y,b.z);
        if(!id) {m_expedition.break_continuity();return;}
        place=biome_name(*id);
    } else if(dim.terrain==Terrain_Mode::Nether) {
        named=m_world_generator->get_biome_name(b.x,b.y,b.z);
        place=named;
    } else place=dim.display_name;
    if(const auto* e=m_expedition.observe(m_world_settings.dimension,place,{b.x,b.y,b.z},
                                          m_day_night_cycle.get_day_count())) {
        award_advancement(Advancements::Id::Scout);
        const auto n=m_expedition.entries().size();
        push_chat_message("Atlas: discovered "+e->place+" (#"+std::to_string(n)+")");
        if(n==1&&m_world_settings.dimension=="overworld"&&m_crypts.available())
            push_chat_message("Press F6 for expeditions and biome discoveries.");
    }
}

bool Game::expedition_command(std::string_view sub,std::size_t number,std::string& reply) {
    if(!m_expedition.available()) {
        reply="Atlas unavailable. The saved journal was left unchanged.";
        return false;
    }
    const auto& entries=m_expedition.entries();
    if(entries.empty()) {reply="Atlas is empty. Explore a loaded biome to discover it.";return true;}
    if(sub=="list") {
        constexpr std::size_t page_size=6;
        const auto pages=(entries.size()+page_size-1)/page_size;
        if(!number||number>pages) {
            reply="Atlas pages: 1-"+std::to_string(pages);return false;
        }
        reply="Atlas "+std::to_string(number)+"/"+std::to_string(pages)+
              " | "+std::to_string(entries.size())+" discoveries";
        for(auto i=(number-1)*page_size;i<std::min(number*page_size,entries.size());++i) {
            const auto& e=entries[i];
            reply+="\n#"+std::to_string(i+1)+" "+e.place+" ["+e.dimension+"]";
        }
        return true;
    }
    if(sub=="latest") number=entries.size();
    const auto* e=m_expedition.find(number);
    if(!e) {reply="Unknown atlas discovery. Use /atlas list.";return false;}
    if(sub=="mark") {
        if(e->dimension!=m_world_settings.dimension) {
            reply="Discovery is in "+e->dimension+". Switch dimensions before placing its marker.";
            return false;
        }
        auto& m=minimap_for_commands();
        const auto name="Atlas "+std::to_string(number);
        const glm::vec3 pos(e->block[0]+.5f,e->block[1],e->block[2]+.5f);
        if(const auto* marker=m.find_named(name)) {
            if(marker->pos==pos) {reply="Waypoint already marked: "+name;return true;}
            reply="Waypoint name already in use: "+name;return false;
        }
        if(!m.add_named(pos,name)) {reply="Could not create atlas waypoint.";return false;}
        reply="Waypoint added: "+name+" ("+e->place+")";
        return true;
    }
    reply="Atlas #"+std::to_string(number)+" "+e->place+" ["+e->dimension+"]"+
          " | first visit day "+std::to_string(e->day);
    if(m_minimap.coordinates)
        reply+="\n"+std::to_string(e->block[0])+", "+std::to_string(e->block[1])+", "+std::to_string(e->block[2]);
    return true;
}


namespace {
using Crypt_Point=Crypt_Expeditions::Point;
std::string crypt_xyz(const Crypt_Point& p) {
    return std::to_string(p[0])+", "+std::to_string(p[1])+", "+std::to_string(p[2]);
}
std::optional<Crypt_Point> crypt_feet(glm::vec3 p) {
    for(int i=0;i<3;++i)if(!std::isfinite(p[i])||std::abs(p[i])>Crypt_Expeditions::coordinate_limit)return {};
    return Crypt_Point{int(std::floor(p.x)),int(std::floor(p.y+.04f)),int(std::floor(p.z))};
}
struct Crypt_Objective {
    const char* title;
    const char* hint;
    const Crypt_Point& point;
    unsigned index;
};
Crypt_Objective crypt_objective(const Crypt_Expeditions::Run& a) {
    if(a.sealed)return {"Return to camp","Open F6 to turn in the expedition",a.route.camp,4};
    if(a.lit==7)return {"Silence the guardian","Break the dungeon spawner, then stand nearby",a.route.spawner,3};
    unsigned slot=0;
    while(a.lit&(1u<<slot))++slot;
    return {Crypt_Expeditions::station_names[slot],"Put a torch on the center floor tile",a.route.stations[slot],slot};
}
}

void Game::close_crypt_menu() {
    m_crypt_menu=false;m_crypt_atlas=false;m_crypt_confirm=false;m_notebook_tab=Notebook_Tab::None;
    m_recipe_query.clear();m_recipe_matches.clear();m_recipe_page=0;m_advancement_page=0;
    m_crypt_menu_error=false;m_crypt_menu_feedback.clear();
    ++m_crypt_menu_revision;
}

void Game::handle_crypt_menu() {
    using A=Crypt_Menu::Action;
    Simulation_Ui_Action_Inbox::Action action;
    action.kind=Simulation_Ui_Action_Inbox::Kind::Expedition_Action;
    const auto& shown=m_frame_input_targets.shown();
    const auto ticket=m_ui_actions.ticket();
    const auto size=get_window_size();
    action.width=size.x;action.height=size.y;
    if(is_key_pressed(GLFW_KEY_ESCAPE)||is_key_pressed(GLFW_KEY_F6))action.expedition=A::Close;
    else if(is_key_pressed(GLFW_KEY_BACKSPACE)&&shown.expedition&&shown.expedition->recipes&&
            shown.expedition_generation==ticket.generation)
        action.kind=Simulation_Ui_Action_Inbox::Kind::Recipe_Backspace;
    else if(is_key_pressed(GLFW_KEY_DELETE)&&shown.expedition&&shown.expedition->recipes&&
            shown.expedition_generation==ticket.generation){
        action.expedition=A::Clear_Query;action.expedition_revision=shown.expedition->revision;
    }
    else if(is_mouse_button_pressed(GLFW_MOUSE_BUTTON_LEFT)&&shown.expedition&&
            shown.expedition_generation==ticket.generation&&
            size.x==shown.expedition_width&&size.y==shown.expedition_height){
        const auto cursor=get_cursor_position();
        const int hit=Crypt_Menu::Layout::fit(size.x,size.y).hit(cursor.x,cursor.y);
        if(hit<0||!shown.expedition->buttons[hit].enabled)return;
        action.expedition=shown.expedition->buttons[hit].action;
        action.expedition_revision=shown.expedition->revision;
    } else return;
    if(m_ui_actions.post(ticket,std::move(action))==Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)
        LOG_WARN("Expedition panel input queue full");
}

namespace {
const std::vector<Recipe_Book::Card>& recipe_notebook_cards(){
    static const auto cards=Recipe_Book::cards();
    return cards;
}
std::string achievement_term(std::string_view kind,std::string_view key){
    return tr("achievement."+std::string(key)+"."+std::string(kind));
}
}

void Game::award_advancement(Advancements::Id id) noexcept {
    if(m_game_mode!=Game_Mode::Survival||m_spectator)return;
    if(!m_advancements.earn(id,m_day_night_cycle.get_day_count()))return;
    try{
        const auto key=Advancements::entries[static_cast<unsigned>(id)].key;
        push_chat_message(tr("achievement.earned",{achievement_term("title",key)}));
        m_audio.play(Audio::Sound::LevelUp,{},.66f,3,true);
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Advancement] Earned "+std::string(key));
    }catch(...){}
}

void Game::refresh_recipe_matches() {
    m_recipe_matches=Recipe_Book::filter(recipe_notebook_cards(),m_recipe_query);
    m_recipe_page=0;
    if(std::getenv("OPTICRAFT_CMDFILE")) {
        const auto title=m_recipe_matches.empty()?std::string("(none)"):recipe_notebook_cards()[m_recipe_matches.front()].name;
        LOG_INFO("[Recipe book] "+m_recipe_query+" -> "+std::to_string(m_recipe_matches.size())+" : "+title);
    }
}

bool Game::arrange_notebook_recipe(){
    using B=Block_Types;
    if(m_game_mode!=Game_Mode::Survival||m_recipe_page>=m_recipe_matches.size())return false;
    const auto* r=recipe_notebook_cards()[m_recipe_matches[m_recipe_page]].craft;
    if(!r)return false;
    const auto pattern=Recipe_Book::pattern(*r);
    if(!r->shapeless&&(r->shaped_height>2||r->shaped_width>2))return false;
    std::array<Recipe_Book::Ingredient,4> wants{};
    if(r->shapeless){
        std::size_t n=0;
        for(auto p:pattern)if(p.item!=B::Air||p.tag>=0){
            if(n==wants.size())return false;
            wants[n++]=p;
        }
    }else for(std::size_t n=0;n<wants.size();++n)wants[n]=pattern[n+n/2];
    const auto& registry=Recipe_Registry::get_instance();
    std::array<B,4> selected{};
    std::array<Item_Stack,Inventory::k_panel_slot_count> owned{};
    for(std::size_t i=0;i<owned.size();++i)owned[i]=m_inventory_ptr->get_panel_slot(i);
    auto selectable=[](const Item_Stack& s){
        return !s.is_empty()&&!s.damage&&s.custom_name.empty()&&!s.enchant_durability&&!s.enchant_efficiency&&
            !s.enchant_fortune&&!s.enchant_sharpness&&!s.enchant_protection&&!s.enchant_looting&&!s.enchant_feather_falling;
    };
    const auto assign=[&](auto&& self,std::size_t n)->bool {
        if(n==wants.size())return true;
        const auto w=wants[n];
        if(w.item==B::Air&&w.tag<0)return self(self,n+1);
        const auto tag=registry.tag_members(w.tag);
        std::array<B,Inventory::k_panel_slot_count> seen{};
        std::size_t count=0;
        for(auto& stack:owned){
            if(!selectable(stack)||(w.tag>=0?std::find(tag.begin(),tag.end(),stack.type)==tag.end():stack.type!=w.item))continue;
            if(std::find(seen.begin(),seen.begin()+count,stack.type)!=seen.begin()+count)continue;
            seen[count++]=stack.type;
            selected[n]=stack.type;
            --stack.count;
            if(self(self,n+1))return true;
            ++stack.count;
        }
        selected[n]=B::Air;return false;
    };
    if(!assign(assign,0))return false;
    std::array<Item_Stack,9> grid{};
    for(std::size_t i=0;i<selected.size();++i)if(selected[i]!=B::Air)grid[i+i/2]={selected[i],1};
    const auto* match=registry.match(grid);
    if(!match||match->output_type!=r->output_type||match->output_count!=r->output_count)return false;
    bool prepared=false;
    Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,
        [&](Inventory& inv){prepared=inv.prepare_craft_grid(selected);});
    if(!prepared)return false;
    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Recipe book] Prepared "+get_block_props(r->output_type).name);
    close_crypt_menu();
    on_inventory_opened();
    return true;
}

void Game::edit_recipe_search(const Simulation_Ui_Action_Inbox::Action& action) {
    if(action.kind==Simulation_Ui_Action_Inbox::Kind::Recipe_Backspace){
        if(m_recipe_query.empty())return;
        Utf8::pop_back(m_recipe_query);
    } else {
        if(!Utf8::is_supported_by_font(action.codepoint)||Utf8::length(m_recipe_query)>=36)return;
        Utf8::append(m_recipe_query,action.codepoint);
    }
    ++m_crypt_menu_revision;
    refresh_recipe_matches();
}

Crypt_Menu Game::make_crypt_menu() const {
    using A=Crypt_Menu::Action;
    Crypt_Menu out;
    out.atlas=m_crypt_atlas;out.revision=m_crypt_menu_revision;
    out.title=tr("crypt.title");out.close_hint="F6 / Esc";
    out.feedback=m_crypt_menu_feedback;out.error=m_crypt_menu_error;
    const auto button=[&](int i,A op,const char* key,bool enabled=true){out.buttons[i]={op,tr(key),enabled};};
    button(0,A::Contracts,"crypt.contracts");
    button(1,A::Atlas,"crypt.atlas");
    button(2,A::Close,"crypt.close");
    button(6,A::Recipes,"notebook.recipes");
    button(7,A::Achievements,"notebook.achievements");
    out.recipes=m_notebook_tab==Notebook_Tab::Recipes;
    out.achievements=m_notebook_tab==Notebook_Tab::Advancements;
    if(out.recipes) {
        const auto total=m_recipe_matches.size();
        out.query=tr("notebook.search")+": "+m_recipe_query+"_";
        button(3,A::Notebook_Prev,"crypt.prev",m_recipe_page>0);
        button(4,A::Notebook_Next,"crypt.next",m_recipe_page+1<total);
        button(5,A::Clear_Query,"notebook.clear",!m_recipe_query.empty());
        if(total==0){out.text[1]=tr("notebook.no_matches");return out;}
        const auto page=std::min(m_recipe_page,total-1);
        const auto& card=recipe_notebook_cards()[m_recipe_matches[page]];
        out.text[1]=std::to_string(page+1)+"/"+std::to_string(total)+"   "+card.name;
        out.show_recipe=true;
        for(auto& slot:out.ingredients)slot.empty=true;
        if(const auto* r=card.craft){
            const auto pattern=Recipe_Book::pattern(*r);
            const auto& registry=Recipe_Registry::get_instance();
            unsigned legends=0;
            std::array<int,3> seen{-1,-1,-1};
            for(std::size_t i=0;i<pattern.size();++i){
                const auto& c=pattern[i];
                auto item=c.item;
                if(c.tag>=0){
                    const auto options=registry.tag_members(c.tag);
                    if(!options.empty()){
                        item=options.front();
                        out.tags[i]=true;
                        if(legends<seen.size()&&std::find(seen.begin(),seen.end(),c.tag)==seen.end()){
                            const std::string label="notebook.tag."+std::string(registry.tag_name(c.tag));
                            auto name=tr(label);
                            if(name==label)name=std::string(registry.tag_name(c.tag));
                            seen[legends]=c.tag;
                            out.legend[legends++]="~ "+name;
                        }
                    }
                }
                if(item!=Block_Types::Air)out.ingredients[i]=make_hud_slot(Item_Stack{item,1});
            }
            out.product=make_hud_slot(Item_Stack{r->output_type,r->output_count});
            out.text[2]=tr(r->shapeless?"notebook.shapeless":"notebook.shaped");
            const auto cells=std::ranges::count_if(pattern,[](const auto& c){return c.item!=Block_Types::Air||c.tag>=0;});
            const bool fits=r->shapeless?cells<=4:(r->shaped_width<=2&&r->shaped_height<=2);
            out.text[3]=tr(fits?"notebook.hand_or_table":"notebook.table");
            if(fits&&m_game_mode==Game_Mode::Survival)button(5,A::Arrange,"notebook.arrange");
        } else {
            const auto& heat=*card.heat;
            out.show_furnace=true;
            out.ingredients[4]=make_hud_slot(Item_Stack{heat.input,1});
            out.product=make_hud_slot(Item_Stack{heat.output,heat.output_count});
            out.text[2]=tr("notebook.furnace")+"   "+std::to_string(static_cast<int>(std::ceil(heat.time_seconds)))+" s";
            out.text[3]=get_block_props(heat.input).name;
        }
        return out;
    }
    if(out.achievements){
        if(!m_advancements.available()){out.text[0]=tr("crypt.unavailable");return out;}
        const auto page=std::min(m_advancement_page,Advancements::entries.size()-1);
        const auto& entry=Advancements::entries[page];
        const auto day=m_advancements.day(static_cast<Advancements::Id>(page));
        out.text[0]=achievement_term("title",entry.key);
        out.text[1]=achievement_term("detail",entry.key);
        out.text[2]=day?tr("achievement.done",{std::to_string(*day)}):tr("achievement.pending");
        out.text[3]=std::to_string(page+1)+"/"+std::to_string(Advancements::entries.size())+
                    "   |   "+tr("achievement.total",{std::to_string(m_advancements.count()),std::to_string(Advancements::entries.size())});
        button(3,A::Notebook_Prev,"crypt.prev",page>0);
        button(4,A::Notebook_Next,"crypt.next",page+1<Advancements::entries.size());
        return out;
    }
    const bool allowed=m_player_ptr&&m_player_ptr->is_alive()&&!m_spectator&&!m_dimension_transition.pending();
    const bool overworld=m_world_settings.dimension=="overworld";
    if(m_crypt_atlas){
        const auto& entries=m_expedition.entries();
        if(!m_expedition.available()){out.text[0]=tr("crypt.unavailable");return out;}
        if(entries.empty()){out.text[0]=tr("crypt.atlas_empty");return out;}
        const auto n=std::clamp(m_crypt_atlas_entry,std::size_t(1),entries.size());
        const auto& e=entries[n-1];
        out.text[0]=std::to_string(n)+"/"+std::to_string(entries.size())+"   "+e.place;
        out.text[1]=e.dimension+"  |  "+tr("crypt.day")+" "+std::to_string(e.day);
        if(m_minimap.coordinates)out.text[2]=crypt_xyz(e.block);
        const bool current=e.dimension==m_world_settings.dimension;
        if(!current)out.text[3]=tr("crypt.other_dimension");
        button(3,A::Prev,"crypt.prev",n>1);
        button(4,A::Next,"crypt.next",n<entries.size());
        button(5,A::Atlas_Mark,"crypt.mark",allowed&&current);
        return out;
    }
    if(!m_crypts.available()){out.text[0]=tr("crypt.unavailable");return out;}
    if(m_crypt_confirm){
        out.text[0]=tr("crypt.confirm_title");
        out.text[1]=tr("crypt.confirm_detail");
        button(3,A::Cancel,"crypt.keep");
        button(5,A::Confirm,"crypt.abandon");
        return out;
    }
    if(m_crypt_search){
        out.text[0]=tr("crypt.searching");
        out.text[1]=tr("crypt.camp")+": "+crypt_xyz(m_crypt_search->camp);
        button(5,A::Abandon,"crypt.abandon");
        return out;
    }
    if(const auto& a=m_crypts.active()){
        const auto o=crypt_objective(*a);
        const char* titles[]={"crypt.vestibule","crypt.gallery","crypt.archive","crypt.guardian","crypt.return"};
        const char* hints[]={"crypt.torch","crypt.torch","crypt.torch","crypt.spawner","crypt.report_hint"};
        out.text[0]=tr(titles[o.index])+"  |  "+crypt_xyz(o.point);
        out.text[1]=overworld?tr(hints[o.index]):tr("crypt.other_dimension");
        out.text[2]=tr("crypt.signals")+": "+std::to_string(std::popcount(a->lit))+"/3";
        out.text[3]=tr("crypt.camp")+": "+crypt_xyz(a->route.camp);
        const auto p=m_player_ptr?crypt_feet(m_player_ptr->get_position()):std::nullopt;
        button(3,A::Mark,"crypt.mark",allowed&&overworld);
        button(4,A::Report,"crypt.report",allowed&&overworld&&a->sealed&&p&&
            Crypt_Expeditions::near(*p,a->route.camp,10,3));
        button(5,A::Abandon,"crypt.abandon");
        return out;
    }
    out.text[0]=tr("crypt.no_contract");
    out.text[1]=overworld?tr("crypt.supplies"):tr("crypt.other_dimension");
    out.text[2]=tr("crypt.completed")+": "+std::to_string(m_crypts.completed());
    if(m_crypts.exhausted())out.text[3]=tr("crypt.full");
    else if(allowed&&overworld&&(!m_player_ptr->is_on_ground()||m_mobs.is_riding()))
        out.text[3]=tr("crypt.ground");
    button(3,A::Start,"crypt.start",allowed&&overworld&&!m_crypts.exhausted()&&
        m_player_ptr->is_on_ground()&&!m_mobs.is_riding());
    return out;
}

void Game::apply_crypt_menu(const Simulation_Ui_Action_Inbox::Action& input) {
    using A=Crypt_Menu::Action;
    const auto action=input.expedition;
    if(action==A::Close){close_crypt_menu();m_ui_actions.reset_session();return;}
    if(input.expedition_revision!=m_crypt_menu_revision||action==A::None)return;
    const auto menu=make_crypt_menu();
    if(!(action==A::Clear_Query&&menu.recipes)&&
       !std::ranges::any_of(menu.buttons,[&](const auto& b){return b.action==action&&b.enabled;}))return;
    ++m_crypt_menu_revision;
    m_crypt_menu_error=false;m_crypt_menu_feedback.clear();
    switch(action){
        case A::Contracts: m_notebook_tab=Notebook_Tab::None;m_crypt_atlas=false;m_crypt_confirm=false;return;
        case A::Atlas: m_notebook_tab=Notebook_Tab::None;m_crypt_atlas=true;m_crypt_confirm=false;return;
        case A::Recipes:
            if(m_notebook_tab!=Notebook_Tab::Recipes){
                m_notebook_tab=Notebook_Tab::Recipes;m_crypt_atlas=false;m_crypt_confirm=false;
                refresh_recipe_matches();
            }
            return;
        case A::Achievements:
            m_notebook_tab=Notebook_Tab::Advancements;m_crypt_atlas=false;m_crypt_confirm=false;
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Advancement menu] "+std::to_string(m_advancements.count())+" earned");
            return;
        case A::Notebook_Prev:
            if(m_notebook_tab==Notebook_Tab::Recipes&&m_recipe_page>0)--m_recipe_page;
            if(m_notebook_tab==Notebook_Tab::Advancements&&m_advancement_page>0)--m_advancement_page;
            return;
        case A::Notebook_Next:
            if(m_notebook_tab==Notebook_Tab::Recipes&&m_recipe_page+1<m_recipe_matches.size())++m_recipe_page;
            if(m_notebook_tab==Notebook_Tab::Advancements&&m_advancement_page+1<Advancements::entries.size())++m_advancement_page;
            return;
        case A::Clear_Query: m_recipe_query.clear();refresh_recipe_matches();return;
        case A::Arrange:
            if(!arrange_notebook_recipe()){
                m_crypt_menu_error=true;
                m_crypt_menu_feedback=tr("notebook.arrange_failed");
            }
            return;
        case A::Prev: if(m_crypt_atlas_entry>1)--m_crypt_atlas_entry;return;
        case A::Next: if(m_crypt_atlas_entry<m_expedition.entries().size())++m_crypt_atlas_entry;return;
        case A::Abandon: m_crypt_confirm=true;return;
        case A::Cancel: m_crypt_confirm=false;return;
        default: break;
    }
    const bool atlas=action==A::Atlas_Mark;
    const char* sub=action==A::Start?"start":action==A::Report?"report":
                    action==A::Confirm?"abandon":"mark";
    if(action==A::Confirm)m_crypt_confirm=false;
    std::string result;
    const bool ok=atlas?expedition_command(sub,m_crypt_atlas_entry,result):crypt_command(sub,result);
    m_crypt_menu_error=!ok;
    m_crypt_menu_feedback=ok&&action==A::Start?tr("crypt.searching"):
        ok&&(action==A::Mark||atlas)?tr("crypt.mark_set"):
        ok&&action==A::Confirm?tr("crypt.cancelled"):result;
    if(std::getenv("OPTICRAFT_CMDFILE"))
        LOG_INFO(std::string("[expedition-ui] ")+(atlas?"atlas ":"")+sub+(ok?" -> ok: ":" -> failed: ")+result);
}

void Game::capture_crypt_tracker(Game_Frame_View& frame,glm::vec3 feet) const {
    if(m_spectator)return;
    if(m_crypt_search) {
        if(m_world_settings.dimension=="overworld")
            frame.crypt_tracker=Crypt_Tracker{"Finding a crypt","Bring 3 torches and a pickaxe",0,false};
        return;
    }
    if(const auto& a=m_crypts.active()) {
        const auto o=crypt_objective(*a);
        if(m_world_settings.dimension!="overworld") {
            frame.crypt_tracker=Crypt_Tracker{"Signal Crypts","Return to the Overworld",a->lit,a->sealed};
            return;
        }
        const auto p=crypt_feet(feet);
        if(!p)return;
        const auto horizontal=int(std::hypot(double(o.point[0])-(*p)[0],double(o.point[2])-(*p)[2]));
        std::string detail=horizontal<=5&&std::abs(o.point[1]-(*p)[1])<=1?o.hint:
            crypt_xyz(o.point)+" | "+std::to_string(horizontal)+"m";
        frame.crypt_tracker=Crypt_Tracker{o.title,std::move(detail),a->lit,a->sealed};
    }
}

void Game::tick_crypt_expedition() {
    if(m_tick.current_tick()%5||(!m_crypt_search&&!m_crypts.active())||!m_player_ptr||!m_chunk_manager_ptr||
       m_dimension_transition.pending()||m_world_settings.dimension!="overworld"||
       m_spectator||!m_player_ptr->is_alive())return;
    const auto p=crypt_feet(m_player_ptr->get_position());
    if(!p)return;
    if(auto& search=m_crypt_search;search) {
        // At most one cached worldgen plan per slice. No waiting for residency,
        // I/O, locking the whole chunk cache or forcing any chunk to generate.
        const auto cell=search->cells[search->next++];
        if(const auto plan=m_world_generator->expedition_dungeon(cell[0],cell[1]);plan){
            Crypt_Expeditions::Route route;
            route.site=cell;route.camp=search->camp;
            const auto world=[&](const Dungeon_Block& b){return Crypt_Point{plan->x+b.x,plan->y+b.y,plan->z+b.z};};
            for(unsigned i=0;i<3;++i)route.stations[i]=world(plan->layout.signal_stations[i]);
            route.spawner=world(plan->layout.spawner);
            if(!Crypt_Expeditions::near(route.camp,route.stations[0],80,512)&&
               m_crypts.start(route,search->survival&&m_game_mode==Game_Mode::Survival)) {
                search.reset();++m_crypt_menu_revision;
                if(m_crypt_menu){m_crypt_menu_feedback=tr("crypt.route_ready");m_crypt_menu_error=false;}
                push_chat_message("Crypt expedition: follow the tracker to the Vestibule. Bring 3 torches and a pickaxe.");
                return;
            }
        }
        if(search->next==search->cells.size()){
            search.reset();++m_crypt_menu_revision;
            if(m_crypt_menu){m_crypt_menu_feedback=tr("crypt.no_site");m_crypt_menu_error=true;}
            push_chat_message("No unsurveyed crypt found within range. Travel farther and try /expedition start.");
        }
        return;
    }
    if(m_game_mode!=Game_Mode::Survival)m_crypts.use_creative();
    const auto& run=*m_crypts.active();
    if(run.sealed)return;
    const auto read=[&](Crypt_Point b)->std::optional<Block_Types>{
        auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(b[0],b[1],b[2]);
        if(!m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z))return {};
        return m_chunk_manager_ptr->get_block_world(b[0],b[1],b[2]);
    };
    for(unsigned i=0;i<3;++i){
        const auto station=run.route.stations[i];
        if((run.lit&(1u<<i))||!Crypt_Expeditions::near(*p,station,3,1))continue;
        if(m_crypts.light(i,*p,read(station)==Block_Types::Torch)){
            ++m_crypt_menu_revision;
            push_chat_message(std::string(Crypt_Expeditions::station_names[i])+" restored. "+
                std::to_string(std::popcount(run.lit))+"/3 signals.");
            m_audio.play(Audio::Sound::Crystal,glm::vec3(station[0],station[1],station[2]),.7f,3);
        }
    }
    if(run.lit==7&&Crypt_Expeditions::near(*p,run.route.spawner,4,1)){
        const auto b=read(run.route.spawner);
        if(m_crypts.seal(*p,b.has_value()&&*b!=Block_Types::Dungeon_Spawner)){
            ++m_crypt_menu_revision;
            push_chat_message("Crypt secured. Return to camp and turn in the expedition with F6.");
        }
    }
}

bool Game::crypt_command(std::string_view sub,std::string& reply) {
    using namespace Crypt_Expeditions;
    if(sub!="status")++m_crypt_menu_revision;
    if(!m_crypts.available()){reply="Crypt ledger is unreadable. The saved file was left unchanged.";return false;}
    if(sub=="status"){
        if(m_crypt_search){reply="Searching for an unsurveyed crypt...";return true;}
        if(const auto& a=m_crypts.active()){
            const auto o=crypt_objective(*a);
            reply="Crypt expedition | "+std::to_string(std::popcount(a->lit))+"/3 signals\n"+
                o.title+std::string(" at ")+crypt_xyz(o.point)+"\n"+o.hint+
                "\nCamp: "+crypt_xyz(a->route.camp);
            return true;
        }
        reply="Signal Crypts | Completed: "+std::to_string(m_crypts.completed())+
            "\n/expedition start - set up camp and search for a crypt.";
        return true;
    }
    if(sub=="abandon"){
        const bool pending=m_crypt_search.has_value();
        m_crypt_search.reset();
        if(!m_crypts.abandon()&&!pending){reply="No active expedition.";return false;}
        reply="Expedition abandoned. Your world and placed blocks were not changed.";return true;
    }
    if(!m_player_ptr||!m_world_generator||!m_chunk_manager_ptr||m_world_settings.dimension!="overworld"||
       m_dimension_transition.pending()||m_spectator||!m_player_ptr->is_alive()){
        reply="In the Overworld, as a living non-spectator player only.";return false;
    }
    const auto p=crypt_feet(m_player_ptr->get_position());
    if(!p){reply="Outside expedition coordinate range.";return false;}
    if(sub=="start"){
        if(m_crypt_search||m_crypts.active()){reply="An expedition is underway. Use /expedition status.";return false;}
        if(m_crypts.exhausted()){reply="The crypt ledger is full.";return false;}
        if(!m_player_ptr->is_on_ground()||m_mobs.is_riding()){
            reply="Stand on solid ground before making camp.";return false;
        }
        auto c=m_chunk_manager_ptr->get_chunk_coords_for_world((*p)[0],(*p)[1],(*p)[2]);
        if(!m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z)){
            reply="Wait for the camp's terrain to load first.";return false;
        }
        const int x=(*p)[0],z=(*p)[2];
        const auto dim=get_dimension_info(m_world_generator->get_dimension_id());
        if(dim.terrain!=Terrain_Mode::Noise){reply="Crypts are not available in this generation mode.";return false;}
        Crypt_Search search;
        search.camp=*p;search.survival=m_game_mode==Game_Mode::Survival;
        constexpr int cell_size=Dungeon_Regions::cell_size;
        const int cx=Dungeon_Regions::floor_div(x,cell_size),cz=Dungeon_Regions::floor_div(z,cell_size);
        std::vector<std::pair<int64_t,Site>> ranked;
        const auto seed=static_cast<uint32_t>(m_world_settings.seed);
        for(int dz=-3;dz<=3;++dz)for(int dx=-3;dx<=3;++dx){
            const Site cell{cx+dx,cz+dz};
            if(m_crypts.surveyed(cell)||Dungeon_Regions::region_hash(seed,cell[0],cell[1],0xD0D07Eull)%100u>=42u)continue;
            const auto [tx,tz]=Dungeon_Regions::centre(seed,cell[0],cell[1]);
            const int64_t vx=int64_t(tx)-x,vz=int64_t(tz)-z;
            const auto d=vx*vx+vz*vz;
            if(d>=88*88&&d<=900*900)ranked.emplace_back(d,cell);
        }
        std::sort(ranked.begin(),ranked.end());
        for(const auto& e:ranked)search.cells.push_back(e.second);
        if(search.cells.empty()){reply="No unvisited crypt in range. Make camp farther away.";return false;}
        m_crypt_search=std::move(search);
        reply="Camp set. Searching for a crypt. Bring 3 torches and a pickaxe.";return true;
    }
    if(!m_crypts.active()){reply="No active expedition. Use /expedition start.";return false;}
    if(sub=="report"){
        if(m_game_mode!=Game_Mode::Survival)m_crypts.use_creative();
        const auto xp=m_crypts.report(*p);
        if(!xp){reply="Restore all signals, clear the spawner and return within 10 blocks of camp.";return false;}
        if(*xp>0){m_inventory_ptr->add_xp(*xp);award_advancement(Advancements::Id::Crypt);}
        reply="Expedition complete. Surveyed crypts: "+std::to_string(m_crypts.completed())+
             (*xp>0?" | +"+std::to_string(*xp)+" XP":" | practice route, no XP");
        return true;
    }
    if(sub=="mark"){
        const auto& a=*m_crypts.active();
        const auto o=crypt_objective(a);
        const auto name=std::string("Crypt ")+std::to_string(a.route.site[0])+":"+
            std::to_string(a.route.site[1])+" "+o.title;
        const glm::vec3 pos(o.point[0]+.5f,o.point[1],o.point[2]+.5f);
        auto& map=minimap_for_commands();
        if(const auto* old=map.find_named(name)){
            if(old->pos!=pos){reply="Waypoint name already in use.";return false;}
            reply="Waypoint already marked: "+name;return true;
        }
        if(!map.add_named(pos,name)){reply="Could not add crypt waypoint.";return false;}
        reply="Waypoint added: "+name;return true;
    }
    return false;
}

void Game::kill_player() {
    if(m_rail_carts.ridden())dismount_rail_cart(false);
    if(m_row_boats.ridden())dismount_row_boat(false);
    m_expedition.break_continuity();
    reset_audio_world();
    m_minimap.bind(dimension_data_file("waypoints"),m_world_settings.seed);
    m_minimap.add_waypoint(m_player_ptr->get_position(),true);
    // Респавн в обоих режимах: в Survival так же случилось бы само после смерти, в Creative
    // игрок неуязвим и иначе команда ничего бы не делала.
    m_player_ptr->respawn(m_spawn_position);
    reset_player_interpolation();
    if (!simulation_owns_view()) m_camera_ptr->set_position(m_spawn_position + glm::vec3(0.0f, m_player_ptr->get_eye_height(), 0.0f));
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

bool Game::build_dungeon(const glm::ivec3& origin, std::uint32_t seed) try {
    if (!m_chunk_manager_ptr) return false;
    const Dungeon_Layout layout = make_dungeon_layout(seed);
    if(layout.rooms.empty())return false;
    // Отладочная команда ставит игрока в первую комнату, а не в её каменный пол.
    const auto& first=layout.rooms.front();
    const glm::ivec3 base{origin.x-first.x,origin.y-1,origin.z-first.z};
    // Подготавливаем полный план и содержимое сундуков до фиксации блоков.
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(layout.blocks.size());
    for(const Dungeon_Block& block:layout.blocks)
        writes.emplace_back(base+glm::ivec3{block.x,block.y,block.z},block.type);
    Block_Entity_Map prepared;
    prepared.reserve(layout.chests.size());
    for(const Dungeon_Block& chest:layout.chests){
        const auto pos=base+glm::ivec3{chest.x,chest.y,chest.z};
        auto entity=Block_Entity::make(Block_Entity_Type::Chest);
        Dungeon_Loot::fill(entity,seed,pos.x,pos.y,pos.z);
        prepared.insert_or_assign(pos,std::move(entity));
    }
    std::vector<glm::ivec3> changed;
    return m_chunk_manager_ptr->set_structure_blocks_world(writes,changed,&prepared);
} catch(const std::bad_alloc&) { return false; }

bool Game::build_mine(const glm::ivec3& origin, std::uint32_t seed) try {
    if(!m_chunk_manager_ptr)return false;
    const Mine_Layout layout=make_mine_layout(seed);
    if(layout.blocks.empty())return false;
    // Enter the first gallery rather than appearing inside its support floor.
    const glm::ivec3 base{origin.x-12,origin.y-2,origin.z-64};
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(layout.blocks.size());
    for(const Mine_Block& b:layout.blocks)
        writes.emplace_back(base+glm::ivec3{b.x,b.y,b.z},b.type);
    Block_Entity_Map prepared;
    prepared.reserve(layout.chests.size());
    for(const Mine_Block& chest:layout.chests){
        const auto pos=base+glm::ivec3{chest.x,chest.y,chest.z};
        auto entity=Block_Entity::make(Block_Entity_Type::Chest);
        Mine_Loot::fill(entity,seed,pos.x,pos.y,pos.z);
        prepared.insert_or_assign(pos,std::move(entity));
    }
    std::vector<glm::ivec3> changed;
    return m_chunk_manager_ptr->set_structure_blocks_world(writes,changed,&prepared);
} catch(const std::bad_alloc&) { return false; }

bool Game::build_temple(const glm::ivec3& origin,std::uint32_t seed,bool ruin) try {
    if(!m_chunk_manager_ptr)return false;
    const Temple_Layout layout=make_temple_layout(seed,ruin);
    if(layout.blocks.empty())return false;
    // The player stands on the approach terrace, one block above its floor.
    const glm::ivec3 base{origin.x-24,origin.y-6,origin.z-40};
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(layout.blocks.size());
    for(const Temple_Block& b:layout.blocks)
        writes.emplace_back(base+glm::ivec3{b.x,b.y,b.z},b.type);
    Block_Entity_Map prepared;
    prepared.reserve(layout.chests.size());
    for(const Temple_Block& chest:layout.chests){
        const auto pos=base+glm::ivec3{chest.x,chest.y,chest.z};
        auto entity=Block_Entity::make(Block_Entity_Type::Chest);
        Temple_Loot::fill(entity,seed,pos.x,pos.y,pos.z);
        prepared.insert_or_assign(pos,std::move(entity));
    }
    std::vector<glm::ivec3> changed;
    return m_chunk_manager_ptr->set_structure_blocks_world(writes,changed,&prepared);
} catch(const std::bad_alloc&) { return false; }

bool Game::build_ocean(const glm::ivec3& origin,std::uint32_t seed,bool ruin) try {
    if(!m_chunk_manager_ptr)return false;
    const Ocean_Layout layout=make_ocean_layout(seed,ruin);
    if(layout.blocks.empty())return false;
    // Player stands just beyond the southern approach to the sunken complex.
    const glm::ivec3 base{origin.x-24,origin.y-6,origin.z-44};
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(layout.blocks.size());
    for(const Ocean_Block& b:layout.blocks)
        writes.emplace_back(base+glm::ivec3{b.x,b.y,b.z},b.type);
    Block_Entity_Map prepared;
    prepared.reserve(layout.chests.size());
    for(const Ocean_Block& chest:layout.chests){
        const auto pos=base+glm::ivec3{chest.x,chest.y,chest.z};
        auto entity=Block_Entity::make(Block_Entity_Type::Chest);
        Ocean_Loot::fill(entity,seed,pos.x,pos.y,pos.z);
        prepared.insert_or_assign(pos,std::move(entity));
    }
    std::vector<glm::ivec3> changed;
    return m_chunk_manager_ptr->set_structure_blocks_world(writes,changed,&prepared);
} catch(const std::bad_alloc&) { return false; }

bool Game::build_fortress(const glm::ivec3& origin,std::uint32_t seed,bool ruined) try {
    if(!m_chunk_manager_ptr)return false;
    const Fortress_Layout layout=make_fortress_layout(seed,ruined);
    if(layout.blocks.empty())return false;
    // Player stands just beyond the southern approach to the sunken complex.
    const glm::ivec3 base{origin.x-32,origin.y-7,origin.z-62};
    std::vector<std::pair<glm::ivec3,Block_Types>> writes;
    writes.reserve(layout.blocks.size());
    for(const Fortress_Block& b:layout.blocks)
        writes.emplace_back(base+glm::ivec3{b.x,b.y,b.z},b.type);
    Block_Entity_Map prepared;
    prepared.reserve(layout.chests.size());
    for(const Fortress_Block& chest:layout.chests){
        const auto pos=base+glm::ivec3{chest.x,chest.y,chest.z};
        auto entity=Block_Entity::make(Block_Entity_Type::Chest);
        Fortress_Loot::fill(entity,seed,pos.x,pos.y,pos.z);
        prepared.insert_or_assign(pos,std::move(entity));
    }
    std::vector<glm::ivec3> changed;
    return m_chunk_manager_ptr->set_structure_blocks_world(writes,changed,&prepared);
} catch(const std::bad_alloc&) { return false; }

bool Game::detonate(const glm::ivec3& center, float radius) {
    if(!m_block_interaction_ptr->explode(center,radius,*m_chunk_manager_ptr,*m_dropped_items_ptr,
                                         m_tnt,m_falling_blocks,m_tick.current_tick()))return false;
    m_audio.play(Audio::Sound::Boom,glm::vec3(center)+glm::vec3(.5f),1.f,5);
    const glm::vec3 c = glm::vec3(center) + glm::vec3(0.5f);
    if(m_logic.has_echo_sensors())try{
        const auto world=make_chunk_world(*m_chunk_manager_ptr);
        m_logic.notify_blast_vibration(world,center);
    }catch(const std::bad_alloc&){}
    const float reach = radius * 2.0f;
    constexpr float k_max_damage = 14.0f;
    m_mobs.damage_in_radius(c,reach,k_max_damage,*m_dropped_items_ptr);
    const float d = glm::distance(m_player_ptr->get_position(), c);
    if (m_game_mode==Game_Mode::Survival && !m_spectator && d < reach) {
        m_player_ptr->take_damage(static_cast<int>(std::ceil(k_max_damage * (1.0f - d / reach))));
    }
    return true;
}

std::filesystem::path Game::dimension_data_file(const char* basename) const {
    const std::string suffix = m_world_settings.dimension == "overworld" ? "" :
                                ("_" + m_world_settings.dimension);
    return m_world_file.get_path().parent_path() / (std::string(basename) + suffix + ".txt");
}

bool Game::load_dimension_deferred_breaks(const std::string& dimension,Deferred_Break_Effects& result) const {
    try {
        const auto suffix=dimension=="overworld"?std::string{}:"_"+dimension;
        const auto path=m_world_file.get_path().parent_path()/("deferred_breaks"+suffix+".txt");
        std::error_code ec;
        const bool exists=fs::exists(path,ec);
        if(ec)return false;
        Deferred_Break_Effects staged;
        if(exists){std::ifstream in(path);if(!in||!staged.load(in))return false;}
        result=std::move(staged);
        return true;
    } catch (...) {return false;}
}

bool Game::load_dimension_potion_clouds(const std::string& dimension,std::vector<Lingering_Potion::Cloud>& result) const{
    try{
        const auto suffix=dimension=="overworld"?std::string{}:"_"+dimension;
        const auto path=m_world_file.get_path().parent_path()/("potion_clouds"+suffix+".txt");
        std::error_code ec;
        const bool exists=fs::exists(path,ec);
        if(ec)return false;
        if(!exists){result.clear();return true;}
        std::ifstream in(path);return in&&Lingering_Potion::load(in,result);
    }catch(...){return false;}
}

bool Game::load_dimension_fuses(const std::string& dimension,Tnt_Queue& result) const {
    try{
        const auto suffix=dimension=="overworld"?std::string{}:"_"+dimension;
        const auto path=m_world_file.get_path().parent_path()/("tnt_fuses"+suffix+".txt");
        std::error_code ec;
        const bool exists=fs::exists(path,ec);
        if(ec)return false;
        Tnt_Queue prepared;
        if(exists){
            std::ifstream in(path);
            // Both startup and dimension reload reset the fixed-tick clock.
            if(!in||!prepared.load(in,0))return false;
        }
        result=std::move(prepared);
        return true;
    }catch(...){return false;}
}

bool Game::load_dimension_drops(const std::string& dimension,std::unique_ptr<Dropped_Item_Manager>& result) const {
    try {
        const auto suffix=dimension=="overworld"?std::string{}:"_"+dimension;
        const auto path=m_world_file.get_path().parent_path()/("dropped_items"+suffix+".txt");
        std::error_code ec;
        const bool exists=fs::exists(path,ec);
        if(ec)return false;
        auto prepared=std::make_unique<Dropped_Item_Manager>();
        if(exists){std::ifstream in(path);if(!in||!prepared->load_streaming(in))return false;}
        result=std::move(prepared);
        return true;
    } catch(const std::exception&) {return false;}
}

bool Game::load_dimension_pets() {
    const auto path=dimension_data_file("pets");
    std::error_code ec;
    const bool exists=fs::exists(path,ec);
    if(ec)return false;
    if(!exists)return true;
    std::ifstream pets(path);
    return pets && m_mobs.load_pets(pets);
}

bool Game::prepare_dimension_pets(const std::string& dimension,Mobs_Update::Prepared_Pets& result) {
    try {
        const auto suffix=dimension=="overworld"?std::string{}:"_"+dimension;
        const auto path=m_world_file.get_path().parent_path()/("pets"+suffix+".txt");
        std::error_code ec;
        const bool exists=fs::exists(path,ec);
        if(ec)return false;
        if(!exists)return m_mobs.prepare_pets(nullptr,result);
        std::ifstream pets(path);
        return pets&&m_mobs.prepare_pets(&pets,result);
    }catch(...){return false;}
}

void Game::load_dimension_fire() {
    m_fire.clear();
    m_tnt.clear();
    m_falling_blocks.clear();
    m_fishing_line.reset();
    m_shield_guard.reset();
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
        if (portals && !m_portal_links.load(portals))
            LOG_ERROR("Invalid portal sites snapshot; rediscovering portals from resident blocks");
    }
    std::ifstream file(m_world_file.get_path().parent_path() / "dimension_positions.txt");
    std::string name;
    glm::vec3 pos{};
    while (file >> std::quoted(name) >> pos.x >> pos.y >> pos.z) {
        if (find_dimension_info(name) && std::isfinite(pos.x) && std::isfinite(pos.y) &&
            std::isfinite(pos.z)) m_dimension_positions[name] = pos;
    }
}

bool Game::save_dimension_positions() const {
    const auto final = m_world_file.get_path().parent_path() / "dimension_positions.txt";
    return Atomic_File::replace(final, [&](std::ostream& out) {
        out << std::setprecision(std::numeric_limits<float>::max_digits10);
        for (const auto& [name, pos] : m_dimension_positions)
            out << std::quoted(name) << ' ' << pos.x << ' ' << pos.y << ' ' << pos.z << '\n';
    });
}

bool Game::switch_dimension(const std::string& requested_name, bool via_portal) {
    const auto* destination=find_dimension_info(requested_name);
    if(m_dimension_reload_incomplete||!destination||!m_player_ptr||!m_chunk_manager_ptr)return false;
    if(m_world_settings.dimension==destination->name)return !m_dimension_transition.pending();
    if(!m_dimension_transition.request(destination->name,via_portal))return false;
    m_tick.request_frame_stop();
    return true;
}

bool Game::recover_dimension_source(const std::string& dir,const std::string& dimension,
    const std::optional<Checkpoint_Integrity::Digest>& source_checkpoint) {
    if(!source_checkpoint)return false;
    // The source checkpoint was confirmed before incomplete was set.
    // Do not call close_world(): it attempts to save the damaged work tree.
    teardown_world();
    Region_File::forget_under(m_world_checkpoint.working());
    m_world_checkpoint.close();
    m_world_dir.clear();
    // open() preserves the abandoned work tree and restores a verified snapshot.
    if(!load_world(dir,source_checkpoint)||m_world_settings.dimension!=dimension)return false;
    m_dimension_landing=true;
    m_portal_exit_lock=true;
    m_portal_cooldown=2.f;
    return true;
}

void Game::process_dimension_transition() {
    if(!m_dimension_transition.pending())return;
    if(!park_simulation_for_lifecycle()||m_tick.in_tick())return;
    if(!service_world_event_barrier())return;
    auto request=m_dimension_transition.take();
    if(!request||!is_world_loaded())return;
    std::string dir,dimension;
    try {dir=m_world_dir;dimension=m_world_settings.dimension;} catch(...) {return;}
    using Result=Dimension_Transition::Result;
    std::optional<Checkpoint_Integrity::Digest> source_checkpoint;
    const auto result=Dimension_Transition::execute(m_dimension_reload_incomplete,
        [&]{return perform_dimension_switch(request->name,request->via_portal,source_checkpoint);},
        [&]{return recover_dimension_source(dir,dimension,source_checkpoint);});
    if(result==Result::Fatal) {
        // A failed recovery cannot safely render, tick or save the partial world.
        // The last confirmed source checkpoint is still on disk.
        std::fputs("Fatal dimension recovery failure; checkpoint retained. Restart OptiCraft.\n",stderr);
        std::fflush(stderr);
        std::_Exit(EXIT_FAILURE);
    }
    m_last_frame_time=glfwGetTime(); // do not turn reload wall time into tick debt
    try {
        if(result==Result::Completed)push_chat_message("Dimension: "+std::string(get_dimension_info(dimension_from_name(request->name)).display_name));
        else if(result==Result::Destination_Unsaved)push_chat_message("Destination loaded; save not confirmed. Retry saving.",true);
        else if(result==Result::Restored)push_chat_message("Dimension transition failed; source checkpoint restored.",true);
        else {m_portal_contact_time=0.f;m_portal_cooldown=2.f;push_chat_message("Dimension transition rejected; source retained.",true);}
    }catch(...) {}
}

Dimension_Transition::Result Game::perform_dimension_switch(const std::string& requested_name, bool via_portal,
    std::optional<Checkpoint_Integrity::Digest>& source_checkpoint) {
    const Dimension_Info* destination = find_dimension_info(requested_name);
    if (m_dimension_reload_incomplete || !destination || !m_player_ptr || !m_chunk_manager_ptr) return Dimension_Transition::Result::Rejected;
    // Preserve internal IDs for saved portals/chunks/positions, even for /portal rift.
    const std::string name = destination->name;
    if (m_world_settings.dimension == name) return Dimension_Transition::Result::Completed;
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

    std::unique_ptr<Dropped_Item_Manager> destination_drops;
    Deferred_Break_Effects destination_breaks;
    Tnt_Queue destination_fuses;
    std::vector<Lingering_Potion::Cloud> destination_clouds;
    Mobs_Update::Prepared_Pets destination_pets;
    if(!load_dimension_drops(name,destination_drops)||!load_dimension_deferred_breaks(name,destination_breaks)||
       !load_dimension_fuses(name,destination_fuses)||!load_dimension_potion_clouds(name,destination_clouds)||
       !prepare_dimension_pets(name,destination_pets)){
        LOG_ERROR("Dimension switch: cannot prepare destination items, deferred effects, fuses or pets; source retained");return Dimension_Transition::Result::Rejected;
    }
    LOG_INFO("Dimension switch " + m_world_settings.dimension + " -> " + name + ": saving source");
    // Переносим лишь следующих питомцев у портала; стоящие на месте остаются в исходном мире.
    if(m_rail_carts.ridden())dismount_rail_cart(false);
    if(m_row_boats.ridden())dismount_row_boat(false);
    if(via_portal && m_mobs.is_riding())apply_mob_result(m_mobs.dismount(false,mob_view(),Mob_Blocked_Fn{}));
    // Commit the source WITH its pets. Only the destination checkpoint publishes the transfer.
    if (!save_world()) return Dimension_Transition::Result::Rejected;
    source_checkpoint=m_world_checkpoint.diagnostic_base();
    if(!source_checkpoint)return Dimension_Transition::Result::Rejected;
    // Allocate all extraction storage before removing any pet. A failed source
    // rewrite (including an exception) restores the original objects in place.
    Mobs_Update::Portal_Companions travelling_pets;
    bool source_written = false;
    try {
        if(via_portal) travelling_pets=m_mobs.take_portal_companions(departure);
        source_written = travelling_pets.empty() || Atomic_File::replace(dimension_data_file("pets"),
            [&](std::ostream& out){ m_mobs.save_pets(out); });
    } catch (...) {
        m_mobs.restore_portal_companions(travelling_pets);
        LOG_ERROR("Dimension switch: companion preparation failed");
        return Dimension_Transition::Result::Rejected;
    }
    if (!source_written) {
        m_mobs.restore_portal_companions(travelling_pets);
        return Dimension_Transition::Result::Rejected;
    }
    // Keep the live objects even if destination reserve fails. The previous
    // committed checkpoint still owns ALL of them in the source dimension.
    m_pending_portal_companions=std::move(travelling_pets);
    m_dimension_reload_incomplete=true;
    m_minimap.reset();m_minimap_entities.clear();
    m_world_settings.dimension = name;
    m_expedition.change_dimension();
    m_deferred_break_effects=std::move(destination_breaks);
    m_pending_portal_type.clear();
    m_pending_command_portal_type.clear();
    m_player_ptr->set_position(intended);
    reload_world(m_generation_folder,std::move(destination_drops),std::move(destination_pets));
    m_tnt=std::move(destination_fuses);
    m_potion_clouds=std::move(destination_clouds);
    m_potion_clouds_dirty=false;
    // reload_world chooses a safe generated floor for new portals. Existing
    // anchors and admin jumps instead restore their exact recorded position.
    const glm::vec3 landing = end_exit ? m_spawn_position :
        (linked || restore_saved) ? intended : m_player_ptr->get_position();
    teleport_player(landing);
    m_pending_companion_landing=landing;
    m_mobs.place_portal_companions(m_pending_portal_companions,landing,*m_chunk_manager_ptr);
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
    m_dimension_reload_incomplete=false;
    if(via_portal&&name=="nether")award_advancement(Advancements::Id::Nether);
    if(via_portal&&name=="end")award_advancement(Advancements::Id::Rift);
    bool landing_saved=false;
    try {landing_saved=save_world();}catch(...){}
    if(!landing_saved) {
        // Destination is live and can be saved again. Do not claim durable
        // completion; in-place rollback of a partially published revision
        // requires separate recovery, not a second destructive reload here.
        try {LOG_ERROR("Dimension switch: landing checkpoint not confirmed; retry saving the destination");}catch(...){}
        return Dimension_Transition::Result::Destination_Unsaved;
    }
    if(via_portal)try {m_audio.play(Audio::Sound::Portal,glm::vec3(0),.8f,3,true);}catch(...){}
    try {LOG_INFO("Dimension switch: completed " + name +
             (linked ? " (existing portal)" : end_exit ? " (world spawn)" : ""));}catch(...){}
    return Dimension_Transition::Result::Completed;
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
    return m_portal_links.remember_with_edit(m_world_settings.dimension, origin, along_z,
        kind == Portal_Placement::Kind::End, [&] {
            return m_chunk_manager_ptr->set_structure_blocks_world(writes, changed);
        });
}

bool Game::build_portal(const std::string& requested_type) {
    const std::string type = (requested_type == "rift" || requested_type == "разлом")
        ? "end" : requested_type;
    if (!m_player_ptr || !m_camera_ptr || !m_chunk_manager_ptr ||
        (type != "nether" && type != "end")) return false;

    const glm::vec3 p = m_player_ptr->get_position();
    glm::vec3 forward = simulation_owns_view() ? Game_Frame_View::vector3(m_simulation_step_view.look.front) : m_camera_ptr->get_front();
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
    return m_portal_links.remember_with_edit(m_world_settings.dimension, f.cell(1,0), along_z,
        false, [&] { return m_chunk_manager_ptr->set_structure_blocks_world(writes,changed); });
}

// 12 side frames are mandatory; the four corners are optional (legacy 16-frame
// structures remain valid). Consume an eye only when its own frame was filled.
bool Game::insert_ender_eye(const glm::ivec3& clicked) {
    if(!m_chunk_manager_ptr) return false;
    auto read=[this](glm::ivec3 p){return portal_resident_block(*m_chunk_manager_ptr,p);};
    if(read(clicked)!=Block_Types::End_Portal_Frame) return false;
    auto filled_read=[&](glm::ivec3 p)->std::optional<Block_Types>{
        if(p==clicked) return Block_Types::End_Portal_Frame_Filled;
        return read(p);
    };
    for(int dx=-2;dx<=2;++dx) for(int dz=-2;dz<=2;++dz) {
        if(std::max(std::abs(dx),std::abs(dz))!=2) continue;
        const glm::ivec3 center=clicked+glm::ivec3(dx,0,dz);
        if(!Portal_Ignition::end_ready(center,filled_read)) continue;
        std::vector<std::pair<glm::ivec3,Block_Types>> writes;
        writes.reserve(10);
        writes.emplace_back(clicked,Block_Types::End_Portal_Frame_Filled);
        for(int z=-1;z<=1;++z) for(int x=-1;x<=1;++x) {
            const auto p=center+glm::ivec3(x,0,z);
            if(read(p)!=Block_Types::End_Portal) writes.emplace_back(p,Block_Types::End_Portal);
        }
        std::vector<glm::ivec3> changed;
        changed.reserve(writes.size());
        if (!m_portal_links.remember_with_edit(m_world_settings.dimension, center, false, true,
                [&] { return m_chunk_manager_ptr->set_structure_blocks_world(writes,changed); })) return false;
        // Feedback must not turn a committed eye insertion into a failed action.
        try { push_chat_message("Rift portal activated"); } catch (const std::bad_alloc&) {}
        return true;
    }
    // Filling an existing solid frame does not remove support. Avoid the generic
    // command route, which can allocate in falling-block notification after commit.
    return m_chunk_manager_ptr->set_block_world(clicked.x,clicked.y,clicked.z,Block_Types::End_Portal_Frame_Filled);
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
    if (!m_player_ptr || !m_chunk_manager_ptr || m_rail_carts.ridden() || m_row_boats.ridden()) return;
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
    (void)switch_dimension(destination, true);
}

std::optional<Block_Types> Game::inspect_block_at(int x,int y,int z) const {
    if(!m_chunk_manager_ptr||y<Config::world_min_y||y>Config::world_max_y)return {};
    const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(x,y,z);
    if(!m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z))return {};
    return m_chunk_manager_ptr->get_block_world(x,y,z);
}

bool Game::set_block_at(int x, int y, int z, Block_Types type) {
    const glm::ivec3 position{x,y,z};
    const auto previous=m_chunk_manager_ptr->get_block_world(x,y,z);
    const bool cuts=type!=Block_Types::Tension_Thread&&previous==Block_Types::Tension_Thread;
    const auto old_meta=cuts?m_chunk_manager_ptr->get_block_meta_world(x,y,z):uint8_t(0);
    const bool ok = m_chunk_manager_ptr->set_block_world(x, y, z, type);
    if(ok)m_falling_blocks.notify(position);
    // Командная запись не проходит через событие добычи. При замене
    // опоры проверяем крепления тем же путём, но не подаём сигнал разрыва.
    if(ok&&previous!=type&&Logic_Manager::is_support(previous)&&!Logic_Manager::is_support(type)){
        for(int side=0;side<6;++side){
            auto result=Deferred_Break_Effects::Result::Retry;
            try{result=check_broken_neighbor(position,side,true);}catch(const std::bad_alloc&){}
            if(result!=Deferred_Break_Effects::Result::Done)
                m_deferred_break_effects.admit(position,side,true);
        }
    }
    if(ok&&cuts)try{
        m_logic.notify_tripwire_cut(make_chunk_world(*m_chunk_manager_ptr),{x,y,z},old_meta);
    }catch(const std::bad_alloc&){}
    // Росток, поставленный командой, тоже должен расти (как посаженный игроком).
    if (ok && m_crops_ptr && Crop_Manager::is_crop_block(type) &&
        (Crop_Manager::stage_of(type)==0||Crop_Manager::fruit_of(Crop_Manager::kind_of(type))!=Block_Types::Air)) {
        m_crops_ptr->plant(glm::ivec3(x, y, z), Crop_Manager::kind_of(type));
    }
    if (ok && m_saplings_ptr && Sapling_Manager::is_sapling(type)) {
        m_saplings_ptr->plant(glm::ivec3(x, y, z), type);
    }
    return ok;
}


void Game::handle_crop_harvest(const glm::ivec3& pos, Block_Types crop_block) {
    static std::mt19937 s_rng(std::random_device{}());
    const bool mature = Crop_Manager::is_mature(crop_block);
    if(mature)award_advancement(Advancements::Id::Harvest);
    const auto kind = Crop_Manager::kind_of(crop_block);
    auto roll = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(s_rng); };
    const glm::vec3 center(pos.x + 0.5f, pos.y + 0.3f, pos.z + 0.5f);
    std::uniform_real_distribution<float> jitter(-1.2f, 1.2f);
    auto drop = [&](Block_Types type, int count) {
        if (count <= 0) return;
        m_dropped_items_ptr->spawn(Item_Stack{type, count}, center,
                                   glm::vec3(jitter(s_rng), 3.0f, jitter(s_rng)));
    };
    if(const auto seed=Crop_Manager::stem_seed(kind);seed!=Block_Types::Air){
        drop(seed,mature?roll(1,3):1);
    }else if (kind == Crop_Kind::Carrot || kind == Crop_Kind::Potato) {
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
