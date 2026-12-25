#include "utils/profiling/Mesh_Trace.h"
//
// Created by noktemor on 11.02.2026.
//

#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"
#include "rendering/vulkan/core/Vulkan_Frame_Telemetry.h"

#include "core/app/Application.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/configs/Config_Camera.h"
#include "utils/configs/Config_Capture.h"
#include "utils/configs/Config_Effects.h"
#include "utils/configs/Config_Items.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_Window.h"
#include "utils/configs/Config_World.h"
#include "utils/logging/Logger.h"
#include "utils/text/Localization.h"
#include "world/generation/Tree_Pack.h"
#include "world/storage/Region_File.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

// Жизненный цикл приложения и внешний цикл кадра.
Game::Game(int width, int height, const std::string& title)
    : m_generation_folder("Classic")
    , m_is_running(false)
    , m_delta_time(0.0f)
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

    // Атласы сначала загружают только метаданные. Vulkan читает PNG
    // напрямую; OpenGL-текстуры создаются лишь при выборе запасного пути.
    auto& atlases=Atlas_Registry::get_instance();
    if (atlases.load_all("assets/atlases",false)==0) return false;
    const auto* blocks_atlas=atlases.get_atlas("blocks_main");
    if (!blocks_atlas) return false;
    m_renderer_ptr->set_texture_atlas(*blocks_atlas);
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

    m_hud_ptr = std::make_unique<Hud>();
    if (!m_hud_ptr->initialize()) return false;

    if(m_audio.initialize()) LOG_INFO("Audio: OpenAL positional sound enabled");
    else LOG_WARN("Audio: OpenAL or playback device unavailable; continuing silently");
    bool selected_vulkan = false;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (m_window_ptr->vulkan_candidate()) {
        try {
            m_vulkan_game_mirror = std::make_unique<OptiCraft::Vulkan::VulkanGameMirror>();
            m_vulkan_game_mirror->initialize(m_window_ptr->vulkan_candidate(), Block_Registry::get_instance(),
                                             blocks_atlas->get_texture().world_palette());
            m_vulkan_post_capable=m_vulkan_game_mirror->supportsPostSettings();
            const auto capacity=m_vulkan_game_mirror->residentCapacity();
            m_vulkan_chunk_feed.setTrackedBudget(capacity);
            m_vulkan_chunk_capture.set_capacity(capacity);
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
    if (!selected_vulkan && !initialize_opengl_resources()) return false;
    m_window_ptr->select_vulkan(selected_vulkan);
    m_input_ptr->rebind_window(m_window_ptr->get_glfw_ptr());
    load_options();
    // Defer migration of a legacy Vulkan radius until GPU-owned world startup
    // succeeds. A Vulkan device without GPU worldgen must retain the old CPU
    // draw distance instead of silently shrinking it.
    apply_render_distances();
    if (!selected_vulkan) LOG_INFO("Primary renderer: OpenGL");

    // Мир не создаётся при старте: игрок сначала выбирает/создаёт его в меню.
    m_application_ptr = std::make_unique<Application>(*this);
    m_application_ptr->initialize();

    m_is_running = true;
    register_tick_systems();
    m_tick.enable_timing(std::getenv("OPTICRAFT_TICK_TELEMETRY") != nullptr);
    // Pre-create the parked-world capture lane outside the frame/autosave pause.
    const char* capture_worker=std::getenv("OPTICRAFT_AUTOSAVE_CAPTURE_WORKER");
    if(!capture_worker||capture_worker[0]!='0')(void)m_autosave_capture_lane.start();
    LOG_INFO("Game initialized successfully");
    return true;
}

void Game::run() {
    LOG_INFO("Starting game loop...");
    m_frame_clock.rebase(glfwGetTime());
    const int test_stall_ms=[] {
        const char* value=std::getenv("OPTICRAFT_TEST_RENDER_STALL_MS");
        if (!value) return 0;
        char* end=nullptr;
        const long ms=std::strtol(value,&end,10);
        return end!=value && *end=='\0' && ms>0 && ms<=2000 ? static_cast<int>(ms):0;
    }();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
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
        if (!switch_to_opengl()) {
            LOG_ERROR("Vulkan recovery: OpenGL unavailable; shutting down");
            return false;
        }
        m_vulkan_lifecycle_worker=nullptr;
        submission_worker.reset();
        LOG_INFO("Vulkan recovery: OpenGL fallback selected");
        m_frame_clock.rebase(glfwGetTime());
        return true;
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
                if (!recover_vulkan_render(error)) break;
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
                        !m_world_session.transition().pending() && !m_world_session.reload_incomplete() &&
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
        const auto step_time = m_frame_clock.begin(glfwGetTime(), m_world_session.autosave().take_pause_seconds());
        m_sim_frame_delta = step_time.elapsed_for_simulation;
        m_delta_time = step_time.delta;
        if (m_frame_clock.report_ready()) {
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
            if (m_vulkan_game_mirror) {
                m_frame_clock.finish_window(m_vulkan_game_mirror->framesPresented());
                OptiCraft::Vulkan::print_frame_window(*m_vulkan_game_mirror, m_vulkan_chunk_feed,
                    m_vulkan_chunk_capture.exchange(), m_frame_clock.stats());
            } else
#endif
            {
                m_frame_clock.finish_window();
                std::cout << "\r[FPSCOUNTER] FPS: " << static_cast<int>(m_frame_clock.stats().fps)
                          << "      " << std::flush;
            }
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
        m_frame_clock.set_update_ms(static_cast<float>((glfwGetTime() - update_begin) * 1000.0));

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
            if (!recover_vulkan_render(error)) break;
            m_application_ptr->render();
        }
#endif
        m_frame_clock.set_render_ms(static_cast<float>((glfwGetTime() - render_begin) * 1000.0));
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
        OptiCraft::Vulkan::write_frame_csv(m_vulkan_game_mirror.get(), is_world_loaded(),
            m_vulkan_chunk_capture.exchange(), m_frame_clock.stats());
#endif
        OC_PLOT("Frame CPU ms", m_frame_clock.stats().raw_ms);
        OC_PLOT("Update CPU ms", m_frame_clock.stats().update_ms);
        OC_PLOT("Render CPU ms", m_frame_clock.stats().render_ms);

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
                if (!recover_vulkan_render(error)) break;
            }
            OC_FRAME_MARK;
            continue;
        }
#endif
        {
            OC_ZONE("Frame tail: GPU present (swap)");
            if(!m_window_ptr->is_vulkan()){
                double last_input=glfwGetTime();
                // Separate opt-in correctness audit, never enabled in timing runs.
                // Sample 4 full first gameplay backbuffers before actual swap.
                static const bool pixel_audit=std::getenv("OPTICRAFT_MESH_FIRST_PIXEL_AUDIT")!=nullptr;
                static unsigned audited_frames=0;
                if(pixel_audit && Mesh_Trace::on() && m_application_ptr->is_playing() && audited_frames<4){
                    const int w=m_window_ptr->get_width(),h=m_window_ptr->get_height();
                    if(w>0 && h>0){
                        std::vector<uint8_t> pixels(size_t(w)*size_t(h)*4);
                        glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
                        int64_t dark=0;
                        for(size_t i=0;i<pixels.size();i+=4)
                            dark+=pixels[i]<4 && pixels[i+1]<4 && pixels[i+2]<4;
                        Mesh_Trace::event("gl_pixels",Mesh_Trace::glFrame.load(std::memory_order_relaxed),
                                          dark,int64_t(w)*h,glGetError());
                        ++audited_frames;
                    }
                }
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
                        !m_world_session.transition().pending() && !m_world_session.reload_incomplete() &&
                        m_window_ptr->is_focused() && m_application_ptr->can_service_playing_while_presenting()){
                        m_input_ptr->update();
                        m_delta_time=dt;
                        m_application_ptr->service_playing_while_presenting(dt);
                    }else{
                        m_input_ptr->refresh_tick_levels(false);
                    }
                });
                m_frame_input_targets.finish(presented);
                if(presented && Mesh_Trace::on() && m_application_ptr->is_playing())
                    Mesh_Trace::event("gl_present",Mesh_Trace::glFrame.load(std::memory_order_relaxed));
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

bool Game::initialize_opengl_resources() {
    try {
        if (!m_window_ptr->initialize_opengl()) return false;
        Mob_Model::open_gl_owner();
        if (!Atlas_Registry::get_instance().upload_to_opengl() ||
            !m_renderer_ptr->initialize("blocks_main") || !m_hud_ptr->initialize_opengl()) {
            LOG_ERROR("Failed to initialize OpenGL resources");
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        LOG_ERROR(std::string("OpenGL initialization failed: ")+e.what());
        return false;
    }
}

bool Game::switch_to_opengl() {
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if (!m_vulkan_game_mirror) return true;
    if (!park_simulation_for_lifecycle()) return false;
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
    if (!initialize_opengl_resources()) return false;
    m_window_ptr->select_vulkan(false);
    apply_opengl_options();
    apply_graphics_settings();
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
    return true;
}

void Game::shutdown() {
    if (m_is_shutdown) {
        return;
    }
    // Autosave capture is synchronously acknowledged by its frontend caller.
    // Join the idle/reusable lane before any simulation/world teardown.
    m_autosave_capture_lane.stop();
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
    if (m_world_session.open()) m_world_session.checkpoint().wait_background();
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
    m_world_session.retire(shutdown_saved ? World_Session::Retirement::Confirmed
                                           : World_Session::Retirement::Preserve_Work);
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
