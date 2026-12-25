#include "utils/profiling/Mesh_Trace.h"
#include "utils/profiling/Save_Phase_Trace.h"
#include "rendering/Frustum.h"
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
#include "world/storage/Anchor_Vault_Save.h"
#include "world/storage/Region_File.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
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
                        const std::string& biome, std::string& error,bool hardcore,Hardcore_Rules::Tier hardcore_tier) {
    const auto directory = World_Catalog::create_world(name, seed_text, mode == Game_Mode::Survival,
        generation_folder, dimension, biome, error,hardcore,hardcore_tier);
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
    m_advancements.reset();m_recipe_knowledge.reset();m_recipe_discovery_stock={};m_recipe_discovery_seen=false;
    m_advancement_glide.reset();
    m_rail_carts.reset();
    m_row_boats.reset();
    m_armor_stands.reset();
    m_item_frames.reset();
    m_sign_edit.reset();m_sign_text.reset();m_book_edit.reset();m_frost_step_anchor.reset();m_frost_step_level=0;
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
    m_anchor_vault={};
    m_anchor_vault_ready=false;
    m_anchor_vault_dirty=false;
    m_chat.reset();
    m_pending_bed_respawn.reset();m_death_return_retry_ticks=0;
    m_hardcore_tier.store(Hardcore_Rules::Tier::Classic,std::memory_order_relaxed);
    m_hardcore.store(Hardcore_Rules::State::Normal,std::memory_order_relaxed);m_hardcore_marker_warning=false;
    m_portal_transit.clear();
    m_fire.clear();
    m_player_burn.clear();
    m_tnt.clear();
    m_falling_blocks.clear();
    m_fishing_line.reset();
    m_player_actions.reset_shield();
    m_deferred_break_effects.clear();
    m_portal_links.clear();
    m_mobs.clear();
    m_bristle_ward_gate.reset();
    m_solar_afterimage = {};
    m_lightning.reset();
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
        if(m_chunk_manager_ptr)m_chunk_manager_ptr->set_autosave_preparation(false);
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
    if(m_chunk_manager_ptr){
        const bool prepare_allowed=is_world_loaded()&&!m_options.diagnostic_wal_enabled&&m_is_running&&
            !m_window_ptr->should_close()&&m_application_ptr->is_playing()&&
            !m_world_session.transition().pending()&&!m_world_session.reload_incomplete();
        m_chunk_manager_ptr->set_autosave_preparation(m_world_session.autosave().preparation_due(
            now,m_world_session.generation(),prepare_allowed,m_world_session.checkpoint().background_pending()));
    }
    if (!m_world_session.autosave().ready(now, m_world_session.generation(), is_world_loaded() && !m_options.diagnostic_wal_enabled,
                          m_world_session.checkpoint().background_pending())) return;
    if (!m_is_running || m_window_ptr->should_close() || !m_application_ptr->is_playing() ||
        m_world_session.transition().pending() || m_world_session.reload_incomplete()) return;
    Save_Phase_Trace::Timer preCapture("org_save_pre_capture",1);
    if (!park_simulation_for_lifecycle()) return;
    preCapture.mark(1);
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
    } else if(m_world_session.autosave().capture_deferred()){
        LOG_INFO("Autosave: region busy; deferred briefly (capture ms="+std::to_string(pause*1000.)+")");
    } else LOG_ERROR("Autosave: capture not accepted; retry scheduled");
}

bool Game::save_world() { return save_world_impl(Save_Mode::Blocking); }

bool Game::save_world_impl(Save_Mode mode) {
    Save_Phase_Trace::Timer saveTrace("org_save_front_phase",mode==Save_Mode::Background);
    if (!park_simulation_for_lifecycle()) return false;
    saveTrace.mark(1);
    if (!m_world_session.open()) return !is_world_loaded();
    validate_world_container();
    if(!recover_detached_container_cursor()){
        LOG_ERROR("Game::save_world: detached container still holds an unrecovered cursor; checkpoint cancelled");
        return false;
    }
    if (m_world_event_delivery_failed || m_tick.has_ready_events()) return false;
    sync_rift_watch_victory();
    if (mode == Save_Mode::Blocking) m_world_session.checkpoint().wait_background();
    // Never publish a work tree with a half-reloaded dimension or pets in transit.
    if (m_world_session.reload_incomplete()) return false;
    if (!m_pending_portal_companions.empty() &&
        (!m_chunk_manager_ptr || !m_mobs.place_portal_companions(m_pending_portal_companions,
            m_pending_companion_landing,*m_chunk_manager_ptr))) return false;
    if (!m_chunk_manager_ptr || !m_player_ptr) return true;
    // A checkpoint taken after a lethal hit but before the next player
    // step may never publish a revived Hardcore survivor.
    if(is_hardcore()&&!hardcore_dead()&&!m_player_ptr->is_alive()){
        start_player_respawn(false);if(!hardcore_dead())return false;
    }
    // Closing immediately after a lethal hit must still commit the source
    // death before saving a return to the Overworld.
    if(!is_hardcore()&&m_game_mode==Game_Mode::Survival&&!m_spectator&&!m_player_ptr->is_alive()&&
       !death_return_pending()&&(m_world_session.settings().dimension=="nether"||m_world_session.settings().dimension=="end"))
        start_player_respawn(false);
    if (!flush_broken_block_effects()) {
        LOG_ERROR("Game::save_world: broken block effects pending; checkpoint cancelled");return false;
    }
    if (!m_logic.flush_piston_effects()) {
        LOG_ERROR("Game::save_world: piston effects pending; checkpoint cancelled");return false;
    }
    // Close optional admission before draining either producer. Background
    // capture sheds reproducible queued caches, not authoritative writes;
    // manual saves retain the original drain. In-flight IO is never interrupted.
    // RAII reopens admission on all exits, after capture/commit.
    saveTrace.mark(2);
    const auto procedural_pause = m_chunk_manager_ptr->pause_procedural_writes(mode==Save_Mode::Background);
    saveTrace.mark(3);
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    // Save runs between frames. Drain accepted GPU disk transactions BEFORE
    // the CPU flush/checkpoint, not during detach after publication.
    if(m_vulkan_game_mirror){
        bool gpu_saved=false;
        dispatch_vulkan_lifecycle([&]{gpu_saved=m_vulkan_game_mirror->flushOwnedWrites();});
        if(!gpu_saved){LOG_ERROR("Game::save_world: GPU persistence failed; world transition cancelled");return false;}
    }
#endif
    saveTrace.mark(4);
    // Handle frontend-facing container changes only on the frontend. Automatic
    // saves already require an empty cursor and no open inventory/container.
    if (mode == Save_Mode::Blocking) {
        if (inventory_panel_open()) on_inventory_closed();
        if (is_container_open()) close_container();
        publish_panel_state();
        if (is_container_open()) return false;
        const bool saved=write_checkpoint_payload(mode);
        saveTrace.mark(5,saved);
        return saved;
    }
    // Simulation is parked and the graphics backend has been handed back.
    // Lend the CPU persistence phase exclusive access to the live world. The
    // frontend only delivers platform events and retains raw input, never
    // draws, advances the world, or runs its close/transition logic here.
    Save_Phase_Trace::Timer captureTrace("org_save_capture_dispatch",1);
    auto captureTask=[this,mode]{return write_checkpoint_payload(mode);};
    const bool persistent=m_autosave_capture_lane.available();
    auto capture=persistent?m_autosave_capture_lane.submit(std::move(captureTask)):
        std::async(std::launch::async,std::move(captureTask));
    // Unlike an async future, a packaged_task future does not join on
    // destruction. Keep exclusive parked-world ownership even if event
    // delivery throws or capture completion exits exceptionally.
    struct Join_Capture {
        std::future<bool>& future;
        ~Join_Capture(){if(future.valid())future.wait();}
    } joinCapture{capture};
    captureTrace.mark(1,persistent);
    while (capture.wait_for(std::chrono::milliseconds(2))!=std::future_status::ready) {
        m_window_ptr->poll_events();
    }
    const bool saved=capture.get();
    captureTrace.mark(2,saved);
    saveTrace.mark(5,saved);
    return saved;
}

bool Game::write_checkpoint_payload(Save_Mode mode) {
    Save_Phase_Trace::Timer saveTrace("org_save_payload_phase",mode==Save_Mode::Background);
    // This thread exclusively captures the parked world's private work
    // tree. Background publication syncs its immutable stage, not each
    // intermediate file. Blocking saves keep the original durability path.
    const Atomic_File::Deferred_Work_Staging workStaging(
        m_world_session.checkpoint().working(),mode==Save_Mode::Background);
    saveTrace.mark(1);
    std::shared_ptr<Checkpoint_Chunk_Overlay> chunk_overlay;
    const char* overlay_flag=std::getenv("OPTICRAFT_AUTOSAVE_CHUNK_OVERLAY");
    bool checkpoint_busy=false;
    const char* try_flag=std::getenv("OPTICRAFT_AUTOSAVE_REGION_TRY");
    const bool overlay_enabled=mode==Save_Mode::Background&&(!overlay_flag||overlay_flag[0]!='0');
    const bool may_defer=overlay_enabled&&(!try_flag||try_flag[0]!='0')&&
        m_world_session.autosave().opportunistic_checkpoint();
    if (!m_chunk_manager_ptr->save_all(overlay_enabled?&chunk_overlay:nullptr,
                                      may_defer?&checkpoint_busy:nullptr)) {
        if(checkpoint_busy){
            m_world_session.autosave().note_checkpoint_busy();
            Mesh_Trace::event("org_save_region_busy",2);
            return false;
        }
        LOG_ERROR("Game::save_world: chunk commit failed; world transition cancelled");
        return false;
    }

    saveTrace.mark(2);
    m_world_session.settings().generation_folder = m_generation_folder;
    m_world_session.settings().hardcore=hardcore_state();
    m_world_session.settings().hardcore_tier=hardcore_tier();
    m_world_session.settings().game_mode = m_game_mode == Game_Mode::Survival ? "survival" : (m_spectator ? "spectator" : "creative");
    m_world_session.settings().last_played = World_Catalog::now_string();
    // An interrupted bed search saves a valid fallback, not a dead body or
    // an unchecked destination. The independent bed anchor remains recorded.
    const bool respawn_snapshot=death_return_pending()||m_pending_bed_respawn||!m_player_ptr->is_alive();
    const glm::vec3 p=respawn_snapshot?m_spawn_position:m_player_ptr->get_position();
    m_world_session.settings().has_player_position = true;
    m_world_session.settings().player_x = p.x;
    m_world_session.settings().player_y = p.y;
    m_world_session.settings().player_z = p.z;
    m_world_session.settings().player_effects=respawn_snapshot?std::string{}:m_player_ptr->effects().serialize();
    m_world_session.settings().player_absorption=respawn_snapshot?0:m_player_ptr->absorption_snapshot();
    m_world_session.settings().player_vitals=respawn_snapshot?Player_Vitals::State{}:m_player_ptr->vitals_snapshot();
    if(std::getenv("OPTICRAFT_CMDFILE"))try{
        LOG_INFO("[Player vitals] Snapshot "+Player_Vitals::encode(*m_world_session.settings().player_vitals));
    }catch(...){}
    m_world_session.settings().player_burn_v1=m_game_mode==Game_Mode::Survival&&m_player_ptr->is_alive()
        ?m_player_burn.pack():0;
    m_world_session.settings().celestial_progress=m_mobs.celestial_progress().encode();
    if(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().storm_raid_v1)
        m_world_session.settings().storm_raid=m_mobs.storm_raid_state();
    if(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().bird_raids_v1)
        m_world_session.settings().bird_raid_last_day=std::max(m_world_session.settings().bird_raid_last_day,m_mobs.bird_raid_last_day());
    if(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().web_riders_v1)
        m_world_session.settings().web_rider_last_day=std::max(m_world_session.settings().web_rider_last_day,
            m_mobs.web_rider_last_day());
    m_world_session.settings().enchant_seed=m_enchant_seed;
    m_dimension_positions[m_world_session.settings().dimension] = p;
    std::optional<Checkpoint_Sidecar_Capture::File> positions_override;
    static const bool memoryPositions=[]{
        const char* v=std::getenv("OPTICRAFT_AUTOSAVE_POSITION_CAPTURE");return !v||v[0]!='0';
    }();
    // Travel positions are always regenerated from the authoritative map,
    // including every blocking save. Only world-open reads the published
    // snapshot; a background save need not rewrite the private work leaf.
    if(mode==Save_Mode::Background&&memoryPositions)try{
        std::ostringstream out;write_dimension_positions(out);
        if(out){
            const auto bytes=out.str();
            if(bytes.size()<=Checkpoint_Sidecar_Capture::position_override_limit){
                positions_override=Checkpoint_Sidecar_Capture::File{"dimension_positions.txt",
                    std::vector<char>(bytes.begin(),bytes.end()),{}};
                if(Mesh_Trace::on())Mesh_Trace::event("org_save_position_capture",bytes.size());
            }
        }
    }catch(...){positions_override.reset();}
    bool ok = positions_override.has_value()||save_dimension_positions();
    saveTrace.mark(3);
    std::vector<Checkpoint_Sidecar_Capture::File> sidecar_overrides;
    size_t deferredBytes=0;
    static const bool memorySidecars=[]{
        const char* v=std::getenv("OPTICRAFT_AUTOSAVE_SIDECAR_MEMORY");return !v||v[0]!='0';
    }();
    bool captureSidecars=mode==Save_Mode::Background&&memorySidecars;
    if(captureSidecars)try{sidecar_overrides.reserve(Checkpoint_Sidecar_Capture::deferred_entry_limit);}
    catch(...){captureSidecars=false;}
    const auto snapshot = [&](const std::filesystem::path& path, auto&& write) {
        // Only allowlisted files are regenerated unconditionally on blocking
        // save. Inactive dimensions were written before their owner switched.
        std::filesystem::path relative;
        bool eligible=false;
        if(captureSidecars&&sidecar_overrides.size()<Checkpoint_Sidecar_Capture::deferred_entry_limit)try{
            relative=path.lexically_relative(m_world_session.checkpoint().working());
            eligible=Checkpoint_Sidecar_Capture::valid_deferred_sidecar_path(relative);
        }catch(...){}
        std::optional<std::vector<char>> captured;
        const bool written=Atomic_File::replace(path,write,true,eligible?&captured:nullptr,
            Checkpoint_Sidecar_Capture::deferred_capture_limit-deferredBytes);
        if(written&&captured){
            deferredBytes+=captured->size();
            sidecar_overrides.push_back({std::move(relative),std::move(*captured),{}});
        }
        // Always try the other files as well, but never report partial success as a full save.
        ok=written&&ok;
    };
    if(m_recipe_knowledge.dirty()) {
        const bool written=Atomic_File::replace(m_world_session.file().get_path().parent_path() / Recipe_Knowledge::filename,
            [&](std::ostream& out){m_recipe_knowledge.write(out);});
        if(written)m_recipe_knowledge.snapshot_written();
        ok=written&&ok;
    }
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
    m_world_session.settings().weather_state=m_weather.snapshot();
    m_world_session.settings().difficulty=get_difficulty();
    if (!m_day_night_cycle.is_frozen()) {
        m_world_session.settings().day_time = m_day_night_cycle.get_normalized_time();
        m_world_session.settings().day_count = m_day_night_cycle.get_day_count();
    }
    if (mode == Save_Mode::Blocking && m_carrier_cargo) close_container();
    snapshot(dimension_data_file("pets"), [&](std::ostream& out){ m_mobs.save_pets(out); });
    snapshot(dimension_data_file("bosses"), [&](std::ostream& out){ m_mobs.save_bosses(out); });
    if(m_mobs.boat_animals_ready())snapshot(dimension_data_file("boat_animals"),[&](std::ostream& out){m_mobs.save_boat_animals(out);});
    snapshot(dimension_data_file("wild_mobs"), [&](std::ostream& out){
        if(Mesh_Trace::on()){
            const auto begin=std::chrono::steady_clock::now();
            m_mobs.save_wild(out);
            Mesh_Trace::event("org_save_wild_rows",
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count());
        }else m_mobs.save_wild(out);
    });
    if(m_mobs.village_watch_needs_snapshot())
        snapshot(dimension_data_file("village_watch"),[&](std::ostream& out){m_mobs.save_village_watch(out);});
    if(m_mobs.marsh_huts_need_snapshot())
        snapshot(dimension_data_file("marsh_huts"),[&](std::ostream& out){m_mobs.save_marsh_huts(out);});
    if(m_world_session.settings().dimension=="overworld"&&m_mobs.cold_families().needs_snapshot())
        snapshot(m_world_session.file().get_path().parent_path()/Cold_Family_Save::filename,[&](std::ostream& out){
            if(!m_mobs.cold_families().save(out))out.setstate(std::ios::failbit);
        });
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
    if(m_anchor_vault_dirty){
        // A failed vault write blocks publication of both sides of the transfer.
        const bool written=m_anchor_vault_ready&&Atomic_File::replace(
            m_world_session.file().get_path().parent_path()/"anchor_vault.bin",
            [&](std::ostream& out){if(!Anchor_Vault_Save::write(out,m_anchor_vault.slots))out.setstate(std::ios::failbit);});
        if(written)m_anchor_vault_dirty=false;
        ok=written&&ok;
    }
    if (m_crops_ptr) snapshot(dimension_data_file("crops"), [&](std::ostream& out){ out << m_crops_ptr->serialize(); });
    if (m_saplings_ptr) snapshot(dimension_data_file("saplings"), [&](std::ostream& out){ out << m_saplings_ptr->serialize(); });
    // All gameplay writers target the working tree; only a complete snapshot is published.
    saveTrace.mark(4);
    if (!ok || !m_world_session.file().save(m_world_session.settings())) return false;
    saveTrace.mark(5);
    std::optional<Checkpoint_Sidecar_Capture::File> map_override;
    if(mode==Save_Mode::Background&&Minimap_Tile_Bytes::checkpoint_enabled()){
        try{
            if(auto map=m_minimap.capture_checkpoint_tiles()){
                const auto relative=map->path.lexically_relative(m_world_session.checkpoint().working());
                if(Minimap_Tile_Bytes::valid_relative(relative)){
                    Mesh_Trace::event("org_save_minimap_capture",map->bytes.size());
                    map_override=Checkpoint_Sidecar_Capture::File{relative,std::move(map->bytes),{}};
                }else m_minimap.flush_tiles(true);
            }
        }catch(...){m_minimap.flush_tiles(true);}
    }else m_minimap.flush_tiles(true);
    m_diagnostic_wal.reset(); // publication may be uncertain even when commit returns false
    saveTrace.mark(6);
    const bool opportunistic=may_defer&&bool(chunk_overlay);
    const bool checkpoint_accepted = mode == Save_Mode::Background
        ? m_world_session.file().capture_checkpoint([&](Checkpoint_Region_Sources regions) {
            Save_Phase_Trace::Timer stageTrace("org_save_start_background",1);
            const auto count=regions.size();
            const bool started=chunk_overlay&&chunk_overlay->size()?
                m_world_session.checkpoint().start_background(std::move(regions),std::move(map_override),
                    std::move(positions_override),std::move(sidecar_overrides),
                    [snapshot=std::move(chunk_overlay)](const std::filesystem::path& stage){return snapshot->apply(stage);}):
                !sidecar_overrides.empty()?
                m_world_session.checkpoint().start_background(std::move(regions),std::move(map_override),std::move(positions_override),std::move(sidecar_overrides)):
                positions_override?
                m_world_session.checkpoint().start_background(std::move(regions),std::move(map_override),std::move(positions_override)):
                map_override?m_world_session.checkpoint().start_background(std::move(regions),std::move(map_override)):
                m_world_session.checkpoint().start_background(std::move(regions));
            stageTrace.mark(1,count,started);
            return started;
        },opportunistic?&checkpoint_busy:nullptr)
        : m_world_session.file().checkpoint([&]{ return m_world_session.checkpoint().commit(); });
    saveTrace.mark(7,checkpoint_accepted);
    if (!checkpoint_accepted) {
        if(checkpoint_busy){
            m_world_session.autosave().note_checkpoint_busy();
            Mesh_Trace::event("org_save_region_busy",1);
            return false;
        }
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
    m_active_difficulty.store(m_options.difficulty.load(std::memory_order_relaxed),std::memory_order_relaxed);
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
    m_hardcore_tier.store(st.hardcore_tier,std::memory_order_relaxed);
    m_hardcore.store(st.hardcore,std::memory_order_relaxed);m_hardcore_marker_warning=false;
    m_active_difficulty.store(Hardcore_Rules::difficulty(st.hardcore,st.difficulty.value_or(m_options.difficulty.load(std::memory_order_relaxed)),st.hardcore_tier),std::memory_order_relaxed);
    m_weather.bind_world(st.seed);
    if(st.weather_state)m_weather.restore(*st.weather_state);
    m_lightning.reset();
    m_diagnostic_wal.reset();
    load_dimension_positions();
    m_generation_folder=st.generation_folder;
    m_game_mode=st.game_mode=="survival"?Game_Mode::Survival:Game_Mode::Creative;
    m_spectator=st.game_mode=="spectator";
    m_dropped_items_ptr=std::move(prepared.drops);
    m_dropped_items_ptr->set_tile_drops(game_rule(World_Game_Rules::Rule::Tile_Drops));
    m_deferred_break_effects=std::move(prepared.breaks);
    m_mobs.install_prepared_pets(std::move(prepared.pets));
    m_recipe_discovery_stock={};m_recipe_discovery_seen=false;
    if(!m_recipe_knowledge.open(m_world_session.file().get_path().parent_path() / Recipe_Knowledge::filename))
        LOG_ERROR("Recipe journal is invalid; keeping the previous file unchanged.");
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
    // Activated once per world, not per dimension. Missing is the legacy
    // empty state. A corrupt data file remains unchanged and cannot be opened.
    m_anchor_vault=Block_Entity::make(Block_Entity_Type::Anchor_Vault);
    m_anchor_vault_dirty=false;
    {
        const auto path=m_world_session.file().get_path().parent_path()/"anchor_vault.bin";
        std::error_code ec;
        const bool present=fs::exists(path,ec);
        m_anchor_vault_ready=!ec;
        if(m_anchor_vault_ready&&present){
            std::ifstream in(path,std::ios::binary);
            m_anchor_vault_ready=in&&Anchor_Vault_Save::read(in,m_anchor_vault.slots);
        }
        if(!m_anchor_vault_ready)LOG_ERROR("Anchor Vault data unavailable; keeping the file unchanged");
    }
    glm::vec3 saved(st.player_x, st.player_y, st.player_z);
    setup_world_objects(st.has_player_position ? &saved : nullptr,std::move(prepared.bosses));
    m_death_return_retry_ticks=0;
    if(st.death_return_pending)m_player_ptr->mark_explicit_death();
    m_tnt=std::move(prepared.fuses);
    m_potion_clouds=std::move(prepared.clouds);
    m_potion_clouds_dirty=false;
    m_loading_world = true;
    m_loading_handoff_pending=false;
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
    m_chunk_manager_ptr->set_attachment_arrival_listener([this](std::vector<glm::ivec3> ladders,std::vector<glm::ivec3> flowers){attachment_arrival_notice(std::move(ladders),std::move(flowers));});
    m_chunk_manager_ptr->set_copper_arrival_listener([this](glm::ivec3 p,Block_Types type,uint8_t meta){
        m_logic.discover_resident_block(p,type,meta);
    });
    m_chunk_manager_ptr->set_gpu_generation_cpu_radius(get_cpu_interaction_radius());
    m_chunk_manager_ptr->set_vulkan_primary(m_window_ptr->is_vulkan());
    m_chunk_manager_ptr->set_surface_proxy_fade_allowed(m_options.chunk_fade_seconds<=0.f);
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_chunk_manager_ptr->set_vulkan_worldgen(&m_vulkan_game_mirror->worldgenRuntime());
#endif
    apply_vertical_distance();
    {
        auto generator = std::make_shared<World_Generator>(m_generation_folder, m_world_session.settings().seed,
                                                         dimension_from_name(m_world_session.settings().dimension));
        generator->set_biome(biome_from_name(m_world_session.settings().biome));
        generator->set_generation_algorithm(m_world_session.settings().generation_algorithm);
        generator->set_hydrology_revision(m_world_session.settings().hydrology_revision);
        generator->set_classic_landmarks(m_world_session.settings().classic_landmarks);
        generator->set_heathwatch_landmarks(m_world_session.settings().heathwatch_landmarks);
        generator->set_stone_borer_nests(m_world_session.settings().stone_borer_nests);
        generator->set_rift_shrines(m_world_session.settings().rift_shrines);
        generator->set_rift_well_rooms(m_world_session.settings().rift_well_rooms);
        generator->set_jungle_shrine_puzzles(m_world_session.settings().jungle_shrine_puzzles);
        generator->set_ocean_salvage_halls(m_world_session.settings().ocean_salvage_halls);
        generator->set_bastion_foundry(m_world_session.settings().bastion_foundry);
        generator->set_rift_pass_routes(m_world_session.settings().rift_pass_routes);
        generator->set_village_night_watch(m_world_session.settings().village_night_watch);
        generator->set_marsh_hut_residents(m_world_session.settings().marsh_hut_residents);
        generator->set_snow_refuges(m_world_session.settings().snow_refuges);
        generator->set_desert_cisterns(m_world_session.settings().desert_cisterns);
        generator->set_mine_broods(m_world_session.settings().mine_broods);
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
    if(m_world_session.settings().player_vitals)
        (void)m_player_ptr->restore_vitals(*m_world_session.settings().player_vitals);
    if(std::getenv("OPTICRAFT_CMDFILE"))try{
        LOG_INFO("[Player vitals] Loaded "+Player_Vitals::encode(m_player_ptr->vitals_snapshot()));
    }catch(...){}
    m_player_ptr->restore_absorption(m_world_session.settings().player_absorption);
    m_player_burn=m_game_mode==Game_Mode::Survival
        ?Player_Burn::State::unpack(m_world_session.settings().player_burn_v1):Player_Burn::State{};
    m_mobs.celestial_progress().restore(m_world_session.settings().celestial_progress);
    if(!m_world_session.settings().player_effects.empty()&&!m_player_ptr->effects().deserialize(m_world_session.settings().player_effects)) LOG_ERROR("Invalid player effect snapshot");
    m_inventory_ptr = std::make_unique<Inventory>();
    m_player_ptr->set_lethal_damage_rescue([](void* owner) noexcept {
        auto& game=*static_cast<Game*>(owner);
        if(game.m_game_mode!=Game_Mode::Survival||game.m_spectator||!game.m_inventory_ptr||
           !game.m_inventory_ptr->consume_held(k_life_charm_item))return false;
        game.m_player_burn.clear();
        try {
            game.m_audio.play(Audio::Sound::Crystal,{},.85f,4,true);
            game.push_chat_message(tr("life_charm.saved"));
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Life Charm] Lethal damage intercepted");
        }catch(...) {}
        return true;
    },this);
    m_inventory_ptr->set_mode(m_game_mode);
    m_mobs.set_peaceful_mode(Difficulty_Rules::is_peaceful(get_difficulty()));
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
    m_pack_cargo.reset();
    m_world_container.clear();
    m_chest_lids={};
    m_enchant_seed = m_world_session.settings().enchant_seed;
    m_chat.clear_log();
    m_mobs.reset_timers();
    load_villagers();
    {std::ifstream wild(dimension_data_file("wild_mobs"));if(wild)m_mobs.load_wild(wild);}
    m_mobs.set_peaceful_mode(Difficulty_Rules::is_peaceful(get_difficulty()));
    m_mobs.open_village_watch(m_world_session.settings().village_night_watch&&
                             m_world_session.settings().generation_algorithm==9u&&
                             m_world_session.settings().dimension=="overworld",dimension_data_file("village_watch"));
    m_mobs.open_marsh_huts(m_world_session.settings().marsh_hut_residents&&m_world_session.settings().classic_landmarks&&
                          m_world_session.settings().generation_algorithm==9u&&
                          m_world_session.settings().dimension=="overworld",dimension_data_file("marsh_huts"));
    m_mobs.open_storm_raid(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().storm_raid_v1,
        m_world_session.settings().seed,m_world_session.settings().storm_raid);
    m_mobs.open_bird_raids(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().bird_raids_v1,
        m_world_session.settings().seed,m_world_session.settings().bird_raid_last_day);
    m_mobs.open_web_riders(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().web_riders_v1,
        m_world_session.settings().seed,m_world_session.settings().web_rider_last_day);
    m_mobs.cold_families().open(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().cold_families_v1,
        m_world_session.file().get_path().parent_path()/Cold_Family_Save::filename);
    m_mobs.install_prepared_bosses(std::move(loaded_bosses));
    {std::ifstream carriers(dimension_data_file("carriers"));if(carriers)m_mobs.load_carriers(carriers);}
    load_rail_carts();
    load_row_boats();
    refresh_rail_cart_residents(false);
    load_armor_stands();
    load_item_frames();
    load_sign_text();
    m_tick.reset();
    m_simulation_tps.invalidate();
    m_player_actions.reset_for_world();
    m_festival_lights.reset();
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
    m_chunk_manager_ptr->set_rift_equipment_rewards(m_world_session.settings().rift_equipment_rewards);
    m_chunk_manager_ptr->set_texture_atlas(m_renderer_ptr->get_texture_atlas());
    m_chunk_manager_ptr->set_world_storage(m_world_session.file(), m_world_generator->get_storage_key());
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_vulkan_graphics_world.invokeOwner([this]{
        m_vulkan_game_mirror->attachWorld(*m_chunk_manager_ptr);
        m_chunk_manager_ptr->set_far_loading_mesh_sink(m_vulkan_game_mirror->loadingFarMeshSink());
        const auto capacity=m_vulkan_game_mirror->cpuMirrorCapacity();
        m_vulkan_chunk_feed.setTrackedBudget(capacity);
        m_vulkan_chunk_capture.set_capacity(capacity);
    });
    // New Chunk_Manager can now emit events with this exact generation. Older
    // producers must not adopt this token after a world reset.
    m_vulkan_feed_source_generation=m_vulkan_feed_lifecycle.generation();
#endif
    apply_render_distances();
    if(m_camera_ptr){const auto look=m_camera_ptr->get_front();m_chunk_manager_ptr->set_surface_view_direction(look.x,look.z);}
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

bool Game::far_horizon_loading_ready() const {
    if(m_chunk_manager_ptr&&!m_chunk_manager_ptr->far_horizon_ready())return false;
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror&&!m_vulkan_game_mirror->farPrewarmReady())return false;
#endif
    return true;
}

bool Game::publish_loading_handoff(){
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_LOADING_FRAME_HANDOFF");return !v||v[0]!='0';}();
    m_loading_handoff_pending=true;
    if(!enabled||!m_window_ptr||!m_window_ptr->is_vulkan()||!m_chunk_manager_ptr)return true;
    const auto expected=m_chunk_manager_ptr->far_horizon_snapshot();
    if(!expected)return true;
    // During loading the frontend owns the parked simulation. The original
    // initialization snapshot can predate the overview; do not expose it as
    // the first playable image. Publish the same immutable source and mask
    // that the loading gate just accepted, before starting gameplay input.
    if(!m_simulation_worker.quiescent()||!m_camera_ptr||!m_player_ptr)return false;
    const auto previous=m_render_frame.acquire();
    const bool already=previous&&previous->game&&previous->game->far_horizon==expected;
    if(!already)publish_frame_view();
    const auto current=m_render_frame.acquire();
    const bool ready=current&&current->game&&current->game->far_horizon==expected;
    if(Mesh_Trace::on())Mesh_Trace::event("org_gameplay_handoff_frame",ready,already,expected->coveredColumns,expected->cells.size());
    return ready;
}
bool Game::pump_world_loading() {
    if (!m_chunk_manager_ptr) return false;
    // update_player_position() already collects completed chunk and mesh jobs. Calling the
    // collectors here as well doubled main-thread chunk insertion during the loading screen.
    const glm::vec3 p = m_player_ptr->get_position();
    const auto* prebuild=std::getenv("OPTICRAFT_MESH_LOADING_WARM");
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    // Start immutable visual meshing before chunk insertion/registration
    // monopolizes the loading frame. No physical readiness gate is changed.
    static const bool earlyHorizon=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_EARLY_LOADING_POLL");return !v||v[0]!='0';}();
    if(earlyHorizon&&(!prebuild||prebuild[0]!='0')&&m_simulation_worker.quiescent()&&m_vulkan_game_mirror&&
       m_camera_ptr&&m_world_generator&&m_window_ptr&&m_window_ptr->get_width()>0&&m_window_ptr->get_height()>0&&
       m_chunk_manager_ptr->collect_far_horizon_loading()){
        auto horizon=m_chunk_manager_ptr->far_horizon_snapshot();
        if(horizon&&Mesh_Trace::on())Mesh_Trace::event("org_far_loading_early_poll",horizon->coveredColumns,horizon->cells.size(),horizon->centerX,horizon->centerZ);
        m_vulkan_game_mirror->prewarmFarHorizon(std::move(horizon));
    }
#endif
    if(m_camera_ptr){const auto look=m_camera_ptr->get_front();m_chunk_manager_ptr->set_surface_view_direction(look.x,look.z);}
    m_chunk_manager_ptr->update_player_position(p.x, p.y, p.z);
    // The same world/renderer owner is parked during loading. Use the
    // retained payloads that ordinary frames already consume; don't alter
    // readback validation, loading progress, collision, or the view radius.
    if((prebuild && prebuild[0]=='0') || !m_simulation_worker.quiescent() ||
       !m_camera_ptr || !m_world_generator || !m_window_ptr ||
       m_window_ptr->get_width()<=0 || m_window_ptr->get_height()<=0)return false;
    const auto eye=current_player_pose().eye();
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror){
        m_vulkan_game_mirror->prewarmFarHorizon(m_chunk_manager_ptr->far_horizon_snapshot());
        if(m_vulkan_game_mirror->pendingUploads()>=16)return false;
        const auto& residents=m_chunk_manager_ptr->get_vulkan_resident_chunks();
        if(residents.empty())return false;
        const auto target=m_chunk_manager_ptr->get_chunk_coords_for_world(
            int(std::floor(eye.x)),int(std::floor(eye.y)),int(std::floor(eye.z)));
        const auto rev=OptiCraft::Vulkan::drainVulkanFeedLifecycle(m_vulkan_feed_lifecycle,m_vulkan_chunk_feed);
        const auto epoch=m_chunk_manager_ptr->vulkan_resident_epoch();
        const int32_t dim=static_cast<int32_t>(m_world_generator->get_dimension_id());
        auto frame=m_vulkan_chunk_capture.exchange().acquire();
        if(!frame || frame->chunkSetEpoch!=epoch || frame->feedRevision!=rev ||
           m_vulkan_chunk_capture.needs_refresh(Chunk::dirty_event_count(),Chunk::interactive_event_count())){
            m_vulkan_chunk_capture.publish(*m_chunk_manager_ptr,residents,eye,
                {dim,m_world_session.generation(),epoch,m_tick.total_ticks(),rev,false});
            frame=m_vulkan_chunk_capture.exchange().acquire();
        }
        if(frame && frame->feedRevision==rev &&
           frame->worldGeneration==m_vulkan_feed_lifecycle.generation() && !frame->chunks.empty()){
            Mesh_Trace::event("vk_while_loading",frame->chunks.size());
            m_vulkan_chunk_feed.setPriorityCenter({target.x,target.y,target.z});
            m_vulkan_chunk_feed.acceptPreparedFrame(*frame,dim,4);
        }
        return false;
    }
#endif
    if(!m_renderer_ptr || m_window_ptr->is_vulkan())return false;
    const auto front=m_camera_ptr->get_front();
    const float aspect=float(m_window_ptr->get_width())/float(m_window_ptr->get_height());
    const auto vp=m_camera_ptr->get_projection_matrix(aspect)*glm::lookAt(eye,eye+front,m_camera_ptr->get_up());
    const Frustum frustum(vp);
    const auto chunks=m_chunk_manager_ptr->get_renderable_chunks(&frustum,&eye,m_options.flora_distance,false);
    const bool ready=m_renderer_ptr->prebuild_loading_meshes(chunks,m_renderer_ptr->chunk_cache_revision(),eye);
    const char* handoff=std::getenv("OPTICRAFT_GL_MESH_HANDOFF");
    return ready && (!handoff || handoff[0]!='0');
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
    m_advancement_glide.reset();
    if (m_input_ptr) m_input_ptr->reset_tick_input();
    m_tick.reset();
    m_simulation_tps.invalidate();
    m_player_actions.reset_for_world();
    m_festival_lights.reset();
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
    m_bristle_ward_gate.reset();
    m_solar_afterimage = {};
    m_lightning.reset();
    m_potion_clouds.clear();
    m_potion_clouds_dirty=false;
    m_deferred_break_effects=std::move(prepared.breaks);
    m_villages.clear();
    load_villagers();
    m_mobs.install_prepared_pets(std::move(prepared.pets));
    {std::ifstream wild(dimension_data_file("wild_mobs"));if(wild)m_mobs.load_wild(wild);}
    m_mobs.set_peaceful_mode(Difficulty_Rules::is_peaceful(get_difficulty()));
    m_mobs.open_village_watch(m_world_session.settings().village_night_watch&&
                             m_world_session.settings().generation_algorithm==9u&&
                             m_world_session.settings().dimension=="overworld",dimension_data_file("village_watch"));
    m_mobs.open_marsh_huts(m_world_session.settings().marsh_hut_residents&&m_world_session.settings().classic_landmarks&&
                          m_world_session.settings().generation_algorithm==9u&&
                          m_world_session.settings().dimension=="overworld",dimension_data_file("marsh_huts"));
    m_mobs.open_storm_raid(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().storm_raid_v1,
        m_world_session.settings().seed,m_world_session.settings().storm_raid);
    m_mobs.open_bird_raids(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().bird_raids_v1,
        m_world_session.settings().seed,m_world_session.settings().bird_raid_last_day);
    m_mobs.open_web_riders(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().web_riders_v1,
        m_world_session.settings().seed,m_world_session.settings().web_rider_last_day);
    m_mobs.cold_families().open(m_world_session.settings().dimension=="overworld"&&m_world_session.settings().cold_families_v1,
        m_world_session.file().get_path().parent_path()/Cold_Family_Save::filename);
    m_mobs.install_prepared_bosses(std::move(prepared.bosses));
    {std::ifstream carriers(dimension_data_file("carriers"));if(carriers)m_mobs.load_carriers(carriers);}
    load_rail_carts();
    load_row_boats();
    refresh_rail_cart_residents(false);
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
    m_dropped_items_ptr->set_tile_drops(game_rule(World_Game_Rules::Rule::Tile_Drops));
    for (const glm::ivec3& position : m_chunk_manager_ptr->take_unloaded_chunk_positions()) {
        m_vulkan_feed_lifecycle.chunkUnloaded({(m_world_generator?static_cast<int32_t>(m_world_generator->get_dimension_id()):0), position.x, position.y, position.z}, m_vulkan_feed_source_generation);
    }
    m_chunk_manager_ptr.reset();
    {
        auto generator = std::make_shared<World_Generator>(generation_folder, m_world_session.settings().seed,
                                                         dimension_from_name(m_world_session.settings().dimension));
        generator->set_biome(biome_from_name(m_world_session.settings().biome));
        generator->set_generation_algorithm(m_world_session.settings().generation_algorithm);
        generator->set_hydrology_revision(m_world_session.settings().hydrology_revision);
        generator->set_classic_landmarks(m_world_session.settings().classic_landmarks);
        generator->set_heathwatch_landmarks(m_world_session.settings().heathwatch_landmarks);
        generator->set_stone_borer_nests(m_world_session.settings().stone_borer_nests);
        generator->set_rift_shrines(m_world_session.settings().rift_shrines);
        generator->set_rift_well_rooms(m_world_session.settings().rift_well_rooms);
        generator->set_jungle_shrine_puzzles(m_world_session.settings().jungle_shrine_puzzles);
        generator->set_ocean_salvage_halls(m_world_session.settings().ocean_salvage_halls);
        generator->set_bastion_foundry(m_world_session.settings().bastion_foundry);
        generator->set_rift_pass_routes(m_world_session.settings().rift_pass_routes);
        generator->set_village_night_watch(m_world_session.settings().village_night_watch);
        generator->set_marsh_hut_residents(m_world_session.settings().marsh_hut_residents);
        generator->set_snow_refuges(m_world_session.settings().snow_refuges);
        generator->set_desert_cisterns(m_world_session.settings().desert_cisterns);
        generator->set_mine_broods(m_world_session.settings().mine_broods);
        m_world_generator = std::move(generator);
    }
    m_mobs.set_biome_lookup([this](int x, int y, int z) { return m_world_generator->get_biome_name(x, y, z); });
    m_chunk_manager_ptr = std::make_unique<Chunk_Manager>(m_options.render_distance, m_simulation_backend_policy.allow_legacy_gpu_worldgen(),
        m_simulation_backend_policy.graphics_owned_legacy_worldgen());
    m_chunk_manager_ptr->set_block_change_listener([this](glm::ivec3 p,auto previous){block_change_tick_notice(p,previous);});
    m_chunk_manager_ptr->set_attachment_arrival_listener([this](std::vector<glm::ivec3> ladders,std::vector<glm::ivec3> flowers){attachment_arrival_notice(std::move(ladders),std::move(flowers));});
    m_chunk_manager_ptr->set_copper_arrival_listener([this](glm::ivec3 p,Block_Types type,uint8_t meta){
        m_logic.discover_resident_block(p,type,meta);
    });
    m_chunk_manager_ptr->set_vulkan_primary(m_window_ptr->is_vulkan());
    m_chunk_manager_ptr->set_surface_proxy_fade_allowed(m_options.chunk_fade_seconds<=0.f);
#if defined(OPTICRAFT_VULKAN_GAME_MIRROR)
    if(m_vulkan_game_mirror)m_chunk_manager_ptr->set_vulkan_worldgen(&m_vulkan_game_mirror->worldgenRuntime());
#endif
    // Пересоздание менеджера не должно сбрасывать дальность прорисовки к значению
    // по умолчанию — иначе выбранная в настройках дальность терялась при смене
    // пресета генерации (F6).
    m_chunk_manager_ptr->set_gpu_generation_cpu_radius(get_cpu_interaction_radius());
    apply_vertical_distance();
    m_chunk_manager_ptr->set_world_generator(m_world_generator);
    m_chunk_manager_ptr->set_rift_equipment_rewards(m_world_session.settings().rift_equipment_rewards);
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

    if(m_camera_ptr){const auto look=m_camera_ptr->get_front();m_chunk_manager_ptr->set_surface_view_direction(look.x,look.z);}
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
