#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"

#include "core/app/Application.h"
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
#include "world/storage/Atomic_File.h"
#include "world/storage/Region_File.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <glm/gtc/matrix_transform.hpp>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;
std::vector<Game::World_Info> Game::list_worlds() const {
    return World_Catalog::list_worlds();
}

bool Game::create_world(const std::string& name, const std::string& seed_text, Game_Mode mode,
                        const std::string& generation_folder, const std::string& dimension,
                        const std::string& biome, std::string& error) {
    const auto directory = World_Catalog::create_world(name, seed_text, mode == Game_Mode::Survival,
        generation_folder, dimension, biome, error);
    return directory && load_world(*directory);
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
    m_world_session.transition().clear();
    m_world_session.detach_frames(); // previous world handles must never enter a new render frame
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
    m_vulkan_chunk_capture.reset();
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
    m_chat.reset();
    m_portal_transit.clear();
    m_fire.clear();
    m_tnt.clear();
    m_falling_blocks.clear();
    m_fishing_line.reset();
    m_player_actions.reset_shield();
    m_deferred_break_effects.clear();
    m_portal_links.clear();
    m_mobs.clear();
    m_solar_afterimage = {};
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
    using Clock = World_Autosave::Clock;
    const auto now = Clock::now();
    if (!m_world_session.open()) {
        (void)m_world_session.autosave().ready(now,m_world_session.generation(),false,false);
        return;
    }
    if (const auto done = m_world_session.checkpoint().poll_background()) {
        if (*done) LOG_INFO("Autosave: checkpoint confirmed");
        else {
            LOG_ERROR("Autosave: checkpoint not confirmed; retry scheduled");
            m_world_session.autosave().publication_failed(now);
        }
    }
    // Диагностический WAL сохраняет синхронные границы. Панели и курсор
    // автосохранение не закрывает и не перемещает.
    if (!m_world_session.autosave().ready(now, m_world_session.generation(), is_world_loaded() && !m_options.diagnostic_wal_enabled,
                          m_world_session.checkpoint().background_pending())) return;
    if (!m_is_running || m_window_ptr->should_close() || !m_application_ptr->is_playing() ||
        m_world_session.transition().pending() || m_world_session.reload_incomplete()) return;
    if (!park_simulation_for_lifecycle()) return;
    const double started = glfwGetTime();
    if (m_world_session.transition().pending() || m_world_session.reload_incomplete() ||
        !m_pending_portal_companions.empty() || inventory_panel_open() || is_container_open() || m_carrier_cargo ||
        (m_inventory_ptr && m_inventory_ptr->has_carried_stack())) return;
    bool accepted = false;
    try { accepted = save_world_impl(Save_Mode::Background); }
    catch (...) { LOG_ERROR("Autosave: capture threw; retry scheduled"); }
    const double pause = std::max(0.0, glfwGetTime() - started);
    m_world_session.autosave().capture_finished(Clock::now(), accepted, pause);
    if (accepted) {
        LOG_INFO("Autosave: immutable snapshot queued; gameplay may resume (capture ms="+std::to_string(pause*1000.)+")");
    } else LOG_ERROR("Autosave: capture not accepted; retry scheduled");
}

bool Game::save_world() { return save_world_impl(Save_Mode::Blocking); }

bool Game::save_world_impl(Save_Mode mode) {
    if (!park_simulation_for_lifecycle()) return false;
    if (!m_world_session.open()) return !is_world_loaded();
    validate_world_container();
    if(!recover_detached_container_cursor()){
        LOG_ERROR("Game::save_world: detached container still holds an unrecovered cursor; checkpoint cancelled");
        return false;
    }
    if (m_world_event_delivery_failed || m_tick.has_ready_events()) return false;
    if (mode == Save_Mode::Blocking) m_world_session.checkpoint().wait_background();
    // Never publish a work tree with a half-reloaded dimension or pets in transit.
    if (m_world_session.reload_incomplete()) return false;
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
    if (mode == Save_Mode::Blocking) {
        if (inventory_panel_open()) on_inventory_closed();
        if (is_container_open()) close_container();
        publish_panel_state();
        if (is_container_open()) return false;
        return write_checkpoint_payload(mode);
    }
    // Simulation is parked and the graphics backend has been handed back.
    // Lend the CPU persistence phase exclusive access to the live world. The
    // frontend only delivers platform events and retains raw input, never
    // draws, advances the world, or runs its close/transition logic here.
    auto capture=std::async(std::launch::async,[this, mode] { return write_checkpoint_payload(mode); });
    while (capture.wait_for(std::chrono::milliseconds(2))!=std::future_status::ready) {
        m_window_ptr->poll_events();
    }
    return capture.get();
}

bool Game::write_checkpoint_payload(Save_Mode mode) {
    if (!m_chunk_manager_ptr->save_all()) {
        LOG_ERROR("Game::save_world: chunk commit failed; world transition cancelled");
        return false;
    }

    m_world_session.settings().generation_folder = m_generation_folder;
    m_world_session.settings().game_mode = m_game_mode == Game_Mode::Survival ? "survival" : (m_spectator ? "spectator" : "creative");
    m_world_session.settings().last_played = World_Catalog::now_string();
    const glm::vec3 p = m_player_ptr->get_position();
    m_world_session.settings().has_player_position = true;
    m_world_session.settings().player_x = p.x;
    m_world_session.settings().player_y = p.y;
    m_world_session.settings().player_z = p.z;
    m_world_session.settings().player_effects=m_player_ptr->effects().serialize();
    m_world_session.settings().player_absorption=m_player_ptr->absorption_snapshot();
    m_world_session.settings().celestial_progress=m_mobs.celestial_progress().encode();
    m_world_session.settings().enchant_seed=m_enchant_seed;
    m_dimension_positions[m_world_session.settings().dimension] = p;
    bool ok = save_dimension_positions();
    const auto snapshot = [&](const std::filesystem::path& path, auto&& write) {
        // Always try the other files as well, but never report partial success as a full save.
        ok = Atomic_File::replace(path, write) && ok;
    };
    if(m_advancements.dirty()) {
        const bool written=Atomic_File::replace(m_world_session.file().get_path().parent_path() / "advancements.txt",
            [&](std::ostream& out){m_advancements.write(out);});
        if(written)m_advancements.snapshot_written();
        ok=written&&ok;
    }
    if(m_expedition.dirty()) {
        const bool written=Atomic_File::replace(m_world_session.file().get_path().parent_path() / "expedition.txt",
            [&](std::ostream& out){m_expedition.write(out);});
        if(written)m_expedition.snapshot_written();
        ok=written&&ok;
    }
    if(m_crypts.dirty()) {
        const bool written=Atomic_File::replace(m_world_session.file().get_path().parent_path() / "crypts.txt",
            [&](std::ostream& out){m_crypts.write(out);});
        if(written)m_crypts.snapshot_written();
        ok=written&&ok;
    }
    if(m_survey_dirty){
        const bool written=Atomic_File::replace(m_world_session.file().get_path().parent_path() / "survey_maps.bin",[&](std::ostream& out){
            if(!m_survey_maps.save(out))out.setstate(std::ios::failbit);
        });
        if(written)m_survey_dirty=false;
        ok=written&&ok;
    }
    snapshot(m_world_session.file().get_path().parent_path() / "portal_sites.txt", [&](std::ostream& out){ m_portal_links.save(out); });
    snapshot(m_world_session.file().get_path().parent_path() / "portal_arrival.txt", [&](std::ostream& out) {
        m_portal_transit.write(out, m_world_session.settings().dimension);
    });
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
        m_world_session.settings().day_time = m_day_night_cycle.get_normalized_time();
        m_world_session.settings().day_count = m_day_night_cycle.get_day_count();
    }
    if (mode == Save_Mode::Blocking && m_carrier_cargo) close_container();
    snapshot(dimension_data_file("pets"), [&](std::ostream& out){ m_mobs.save_pets(out); });
    snapshot(dimension_data_file("bosses"), [&](std::ostream& out){ m_mobs.save_bosses(out); });
    snapshot(dimension_data_file("wild_mobs"), [&](std::ostream& out){ m_mobs.save_wild(out); });
    snapshot(dimension_data_file("carriers"), [&](std::ostream& out){ m_mobs.save_carriers(out); });
    if (m_world_session.settings().dimension == "overworld") {
        snapshot(dimension_data_file("villagers"), [&](std::ostream& out){ out << m_villages.serialize(); });
    }
    snapshot(dimension_data_file("deferred_breaks"), [&](std::ostream& out){ m_deferred_break_effects.save(out); });
    snapshot(dimension_data_file("copper_logic"), [&](std::ostream& out){ m_logic.save(out); });
    if (m_inventory_ptr) {
        m_inventory_ptr->drop_carried_into_inventory();
        snapshot(m_world_session.file().get_path().parent_path() / "inventory.txt", [&](std::ostream& out){ out << m_inventory_ptr->serialize(); });
    }
    if (m_crops_ptr) snapshot(dimension_data_file("crops"), [&](std::ostream& out){ out << m_crops_ptr->serialize(); });
    if (m_saplings_ptr) snapshot(dimension_data_file("saplings"), [&](std::ostream& out){ out << m_saplings_ptr->serialize(); });
    // All gameplay writers target the working tree; only a complete snapshot is published.
    if (!ok || !m_world_session.file().save(m_world_session.settings())) return false;
    m_minimap.flush_tiles(true);
    m_diagnostic_wal.reset(); // publication may be uncertain even when commit returns false
    const bool checkpoint_accepted = mode == Save_Mode::Background
        ? m_world_session.file().capture_checkpoint([&](Checkpoint_Region_Sources regions) {
            return m_world_session.checkpoint().start_background(std::move(regions));
        })
        : m_world_session.file().checkpoint([&]{ return m_world_session.checkpoint().commit(); });
    if (!checkpoint_accepted) {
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
    m_world_session.retire(World_Session::Retirement::Confirmed);
    return true;
}

bool Game::delete_world(const std::string& dir) {
    if (dir.empty() || dir == m_world_session.directory()) return false;
    std::error_code ec;
    const fs::path path = World_Catalog::world_path(dir);
    if (!fs::exists(path, ec)) return false;
    Region_File::forget_under(path);
    fs::remove_all(path, ec);
    return !ec;
}

bool Game::load_world(const std::string& dir) {
    OC_ZONE("Game::load_world");
    if (!park_simulation_for_lifecycle()) return false;
    if (is_world_loaded() && dir==m_world_session.directory()) return true;
    auto candidate=World_Session::prepare_open(World_Catalog::world_path(dir),dir,
                                               World_Catalog::generation_algorithm);
    if (!candidate) {
        LOG_ERROR("Cannot prepare world metadata, portal arrival or lock: "+dir);
        return false;
    }
    auto payload=prepare_world_data(candidate->metadata.file,candidate->metadata.settings.dimension);
    if (!payload) {
        LOG_ERROR("Cannot prepare world items, deferred effects, pets or bosses: "+dir);
        return false;
    }
    // К этому моменту входной снимок полностью подготовлен. Если
    // сохранение старого мира не удалось, кандидат ничего не заменяет.
    if (is_world_loaded() && !close_world()) return false;
    m_portal_transit=m_world_session.activate(std::move(*candidate));
    activate_world_payload(std::move(*payload));
    return true;
}

void Game::activate_world_payload(Prepared_World_Data prepared) {
    const auto& st=m_world_session.settings();
    m_diagnostic_wal.reset();
    load_dimension_positions();
    m_generation_folder=st.generation_folder;
    m_game_mode=st.game_mode=="survival"?Game_Mode::Survival:Game_Mode::Creative;
    m_spectator=st.game_mode=="spectator";
    m_dropped_items_ptr=std::move(prepared.drops);
    m_deferred_break_effects=std::move(prepared.breaks);
    m_mobs.install_prepared_pets(std::move(prepared.pets));
    if(!m_advancements.open(m_world_session.file().get_path().parent_path() / "advancements.txt"))
        LOG_ERROR("Advancements ledger is invalid; keeping the previous file unchanged.");
    if(!m_expedition.open(m_world_session.file().get_path().parent_path() / "expedition.txt"))
        LOG_ERROR("Expedition journal is invalid; keeping the previous file unchanged.");
    if(!m_crypts.open(m_world_session.file().get_path().parent_path() / "crypts.txt"))
        LOG_ERROR("Crypt ledger is invalid; keeping the previous file unchanged.");
    m_survey_maps.clear();m_survey_open=0;m_survey_dirty=false;m_survey_available=true;
    {
        const auto path=m_world_session.file().get_path().parent_path()/"survey_maps.bin";
        std::error_code ec;
        if(std::filesystem::exists(path,ec)){
            std::ifstream survey(path,std::ios::binary);
            try {m_survey_available=survey&&m_survey_maps.open(survey);}
            catch(const std::bad_alloc&){m_survey_available=false;}
        }else if(ec)m_survey_available=false;
        if(!m_survey_available)LOG_ERROR("Survey maps invalid; leaving original file unchanged");
    }
    glm::vec3 saved(st.player_x, st.player_y, st.player_z);
    setup_world_objects(st.has_player_position ? &saved : nullptr,std::move(prepared.bosses));
    m_tnt=std::move(prepared.fuses);
    m_potion_clouds=std::move(prepared.clouds);
    m_potion_clouds_dirty=false;
    m_loading_world = true;
    // A load may occur in the middle of a frontend frame. Do not apply the
    // previous world's frame delta to the new scheduler, or count load time.
    m_sim_frame_delta=0.;
    m_frame_clock.rebase(glfwGetTime());
    LOG_INFO("Loaded world \"" + st.name + "\" from " + m_world_session.file().get_path().string());
}

void Game::setup_world_objects(const glm::vec3* saved_position,Mobs_Update::Prepared_Bosses loaded_bosses) {
    m_chunk_manager_ptr = std::make_unique<Chunk_Manager>(m_options.render_distance, m_simulation_backend_policy.allow_legacy_gpu_worldgen(),
        m_simulation_backend_policy.graphics_owned_legacy_worldgen());
    m_chunk_manager_ptr->set_block_change_listener([this](glm::ivec3 p,auto previous){block_change_tick_notice(p,previous);});
    m_chunk_manager_ptr->set_gpu_generation_cpu_radius(get_cpu_interaction_radius());
    m_chunk_manager_ptr->set_vulkan_primary(m_window_ptr->is_vulkan());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_chunk_manager_ptr->set_vulkan_worldgen(&m_vulkan_game_mirror->worldgenRuntime());
#endif
    apply_vertical_distance();
    {
        auto generator = std::make_shared<World_Generator>(m_generation_folder, m_world_session.settings().seed,
                                                         dimension_from_name(m_world_session.settings().dimension));
        generator->set_biome(biome_from_name(m_world_session.settings().biome));
        generator->set_generation_algorithm(m_world_session.settings().generation_algorithm);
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
    m_player_ptr->restore_absorption(m_world_session.settings().player_absorption);
    m_mobs.celestial_progress().restore(m_world_session.settings().celestial_progress);
    if(!m_world_session.settings().player_effects.empty()&&!m_player_ptr->effects().deserialize(m_world_session.settings().player_effects)) LOG_ERROR("Invalid player effect snapshot");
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
        std::ifstream inv(m_world_session.file().get_path().parent_path() / "inventory.txt");
        if (inv) {
            const std::string text{std::istreambuf_iterator<char>(inv), std::istreambuf_iterator<char>()};
            m_inventory_ptr->deserialize(text);
        }
    }
    sync_thorn_crown(false);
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
    m_world_container.clear();
    m_enchant_seed = m_world_session.settings().enchant_seed;
    m_chat.clear_log();
    m_mobs.reset_timers();
    load_villagers();
    {std::ifstream wild(dimension_data_file("wild_mobs"));if(wild)m_mobs.load_wild(wild);}
    m_mobs.install_prepared_bosses(std::move(loaded_bosses));
    {std::ifstream carriers(dimension_data_file("carriers"));if(carriers)m_mobs.load_carriers(carriers);}
    load_rail_carts();
    load_row_boats();
    load_armor_stands();
    load_item_frames();
    load_sign_text();
    m_tick.reset();
    m_simulation_tps.invalidate();
    m_player_actions.reset_for_world();
    (void)m_input_ptr->latch_tick_input(false);
    // Цикл принадлежит измерению: там, где время не идёт (Fixed), оно заморожено на своей отметке,
    // иначе — идёт и восстанавливается из world.json.
    {
        const Dimension_Info& dim = get_dimension_info(dimension_from_name(m_world_session.settings().dimension));
        const bool fixed = dim.time_mode == Time_Mode::Fixed;
        m_day_night_cycle.set_frozen(fixed);
        m_day_night_cycle.set_normalized_time(fixed ? dim.fixed_time : m_world_session.settings().day_time);
        if (!fixed) m_day_night_cycle.set_day_count(m_world_session.settings().day_count);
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
    m_chunk_manager_ptr->set_world_storage(m_world_session.file(), m_world_generator->get_storage_key());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_vulkan_graphics_world.invokeOwner([this]{
        m_vulkan_game_mirror->attachWorld(*m_chunk_manager_ptr);
        const auto capacity=m_vulkan_game_mirror->cpuMirrorCapacity();
        m_vulkan_chunk_feed.setTrackedBudget(capacity);
        m_vulkan_chunk_capture.set_capacity(capacity);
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

void Game::reload_world(const std::string& generation_folder,Prepared_World_Data prepared) {
    if (!park_simulation_for_lifecycle()) throw std::runtime_error("Unsafe dimension reload after simulation failure");
    m_iso_capture_ptr.reset();
    reset_audio_world();
    // Dimension reload replaces world-owned objects without calling close_world().
    // Invalidate both publication channels before releasing their source data.
    m_world_session.detach_frames();
    m_frame_input_targets.invalidate();
    m_render_frame.invalidate();
    m_frame_view.invalidate();
    m_entity_frame.invalidate();
    m_world_frame.invalidate();
    m_vulkan_chunk_capture.reset();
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
    m_player_actions.reset_for_world();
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
    m_portal_transit.clear();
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
    m_solar_afterimage = {};
    m_potion_clouds.clear();
    m_potion_clouds_dirty=false;
    m_deferred_break_effects=std::move(prepared.breaks);
    m_villages.clear();
    load_villagers();
    m_mobs.install_prepared_pets(std::move(prepared.pets));
    {std::ifstream wild(dimension_data_file("wild_mobs"));if(wild)m_mobs.load_wild(wild);}
    m_mobs.install_prepared_bosses(std::move(prepared.bosses));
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
    m_tnt=std::move(prepared.fuses);
    m_potion_clouds=std::move(prepared.clouds);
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
    m_dropped_items_ptr=std::move(prepared.drops);
    for (const glm::ivec3& position : m_chunk_manager_ptr->take_unloaded_chunk_positions()) {
        m_vulkan_feed_lifecycle.chunkUnloaded({(m_world_generator?static_cast<int32_t>(m_world_generator->get_dimension_id()):0), position.x, position.y, position.z}, m_vulkan_feed_source_generation);
    }
    m_chunk_manager_ptr.reset();
    {
        auto generator = std::make_shared<World_Generator>(generation_folder, m_world_session.settings().seed,
                                                         dimension_from_name(m_world_session.settings().dimension));
        generator->set_biome(biome_from_name(m_world_session.settings().biome));
        generator->set_generation_algorithm(m_world_session.settings().generation_algorithm);
        m_world_generator = std::move(generator);
    }
    m_mobs.set_biome_lookup([this](int x, int y, int z) { return m_world_generator->get_biome_name(x, y, z); });
    m_chunk_manager_ptr = std::make_unique<Chunk_Manager>(m_options.render_distance, m_simulation_backend_policy.allow_legacy_gpu_worldgen(),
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
    m_chunk_manager_ptr->set_world_storage(m_world_session.file(), m_world_generator->get_storage_key());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_vulkan_graphics_world.invokeOwner([this]{
        m_vulkan_game_mirror->attachWorld(*m_chunk_manager_ptr);
        const auto capacity=m_vulkan_game_mirror->cpuMirrorCapacity();
        m_vulkan_chunk_feed.setTrackedBudget(capacity);
        m_vulkan_chunk_capture.set_capacity(capacity);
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
        ? dim.fixed_time : m_world_session.settings().day_time);
    if (dim.time_mode == Time_Mode::Cycle) m_day_night_cycle.set_day_count(m_world_session.settings().day_count);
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
