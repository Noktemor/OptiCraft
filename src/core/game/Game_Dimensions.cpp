#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"

#include "math/Math_Helpers.h"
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
#include "world/portals/Portal_Ignition.h"
#include "world/portals/Portal_Placement.h"
#include "world/portals/Rift_Lens_Guide.h"
#include "world/storage/Atomic_File.h"
#include "world/storage/Region_File.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <iomanip>
#include <limits>
#include <optional>
#include <string_view>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;
std::filesystem::path Game::dimension_data_file(const char* basename) const {
    return World_Session::dimension_file(m_world_session.file(),m_world_session.settings().dimension,basename);
}

std::optional<Game::Prepared_World_Data> Game::prepare_world_data(const World_File& file,const std::string& dimension) {
    try {
        Prepared_World_Data prepared;
        prepared.drops=std::make_unique<Dropped_Item_Manager>();
        const auto read_optional=[&](const char* name,auto&& read,bool limit_size=false) {
            const auto path=World_Session::dimension_file(file,dimension,name);
            std::error_code ec;
            const bool present=fs::exists(path,ec);
            if (ec) return false;
            if (!present) return read(nullptr);
            if (limit_size && (fs::file_size(path,ec)>64ull*1024*1024||ec)) return false;
            std::ifstream in(path);
            return in&&read(&in);
        };
        // Общий маршрут открытия и смены измерения: любая ошибка
        // обязательного входного файла отклоняет подготовку целиком.
        if (!read_optional("dropped_items",[&](std::istream* in){return !in||prepared.drops->load_streaming(*in);}) ||
            !read_optional("deferred_breaks",[&](std::istream* in){return !in||prepared.breaks.load(*in);}) ||
            !read_optional("tnt_fuses",[&](std::istream* in){return !in||prepared.fuses.load(*in,0);}) ||
            !read_optional("potion_clouds",[&](std::istream* in){return !in||Lingering_Potion::load(*in,prepared.clouds);}) ||
            !read_optional("pets",[&](std::istream* in){return m_mobs.prepare_pets(in,prepared.pets);}) ||
            !read_optional("bosses",[&](std::istream* in){return Mobs_Update::prepare_bosses(in,prepared.bosses);},true))
            return std::nullopt;
        return prepared;
    } catch (...) { return std::nullopt; }
}

void Game::load_dimension_fire() {
    m_fire.clear();
    m_tnt.clear();
    m_falling_blocks.clear();
    m_fishing_line.reset();
    m_player_actions.reset_shield();
    std::ifstream fires(dimension_data_file("fires"));
    if (fires) m_fire.load(fires);
    m_fire_damage_timer = 0.f;
    if(m_player_ptr)m_player_ptr->reset_cactus_contact();
    m_fire_ward_credit.reset();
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
    m_portal_links.remember({m_world_session.settings().dimension,
                             glm::ivec3(inner_x, bottom_y - 1, inner_z), along_z, false});
}

void Game::load_dimension_positions() {
    m_dimension_positions.clear();
    m_portal_links.clear();
    {
        std::ifstream portals(m_world_session.file().get_path().parent_path() / "portal_sites.txt");
        if (portals && !m_portal_links.load(portals))
            LOG_ERROR("Invalid portal sites snapshot; rediscovering portals from resident blocks");
    }
    std::ifstream file(m_world_session.file().get_path().parent_path() / "dimension_positions.txt");
    std::string name;
    glm::vec3 pos{};
    while (file >> std::quoted(name) >> pos.x >> pos.y >> pos.z) {
        if (find_dimension_info(name) && std::isfinite(pos.x) && std::isfinite(pos.y) &&
            std::isfinite(pos.z)) m_dimension_positions[name] = pos;
    }
}

void Game::write_dimension_positions(std::ostream& out) const {
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
    for (const auto& [name, pos] : m_dimension_positions)
        out << std::quoted(name) << ' ' << pos.x << ' ' << pos.y << ' ' << pos.z << '\n';
}
bool Game::save_dimension_positions() const {
    const auto final = m_world_session.file().get_path().parent_path() / "dimension_positions.txt";
    return Atomic_File::replace(final,[&](std::ostream& out){write_dimension_positions(out);},false);
}

bool Game::switch_dimension(const std::string& requested_name, bool via_portal) {
    const auto* destination=find_dimension_info(requested_name);
    if(m_world_session.reload_incomplete()||!destination||!m_player_ptr||!m_chunk_manager_ptr)return false;
    if(death_return_pending()&&(via_portal||destination->name!=std::string_view("overworld")))return false;
    if(m_world_session.settings().dimension==destination->name)return !m_world_session.transition().pending();
    if(!m_world_session.transition().request(destination->name,via_portal))return false;
    m_tick.request_frame_stop();
    return true;
}

bool Game::recover_dimension_source() {
    // Не вызываем close_world(): частично подключённое назначение нельзя
    // публиковать. Хранилище восстановит исходный снимок под той же блокировкой.
    teardown_world();
    auto source=m_world_session.restore_source(m_world_session.settings().generation_algorithm);
    if (!source) return false;
    auto payload=prepare_world_data(source->file,source->settings.dimension);
    if (!payload) return false;
    m_portal_transit=m_world_session.install_metadata(std::move(*source));
    activate_world_payload(std::move(*payload));
    m_portal_transit.protect_recovered_landing();
    if(death_return_pending())m_death_return_retry_ticks=100;
    return true;
}

void Game::process_dimension_transition() {
    if(!m_world_session.transition().pending())return;
    if(!park_simulation_for_lifecycle()||m_tick.in_tick())return;
    if(!service_world_event_barrier())return;
    auto request=m_world_session.transition().take();
    if(!request||!is_world_loaded())return;
    using Result=Dimension_Transition::Result;
    const auto result=m_world_session.execute_transition(
        [&]{return perform_dimension_switch(request->name,request->via_portal);},
        [&]{return recover_dimension_source();});
    if(result==Result::Fatal) {
        // A failed recovery cannot safely render, tick or save the partial world.
        // The last confirmed source checkpoint is still on disk.
        std::fputs("Fatal dimension recovery failure; checkpoint retained. Restart OptiCraft.\n",stderr);
        std::fflush(stderr);
        std::_Exit(EXIT_FAILURE);
    }
    m_frame_clock.rebase(glfwGetTime()); // do not turn reload wall time into tick debt
    try {
        if(result==Result::Completed)push_chat_message("Dimension: "+std::string(get_dimension_info(dimension_from_name(request->name)).display_name));
        else if(result==Result::Destination_Unsaved)push_chat_message("Destination loaded; save not confirmed. Retry saving.",true);
        else if(result==Result::Restored) {
            LOG_WARN("Dimension switch: source checkpoint restored after failed attachment");
            push_chat_message("Dimension transition failed; source checkpoint restored.",true);
        }
        else {m_portal_transit.reject_travel();push_chat_message("Dimension transition rejected; source retained.",true);}
    }catch(...) {}
}

Dimension_Transition::Result Game::perform_dimension_switch(const std::string& requested_name, bool via_portal) {
    const Dimension_Info* destination = find_dimension_info(requested_name);
    if (m_world_session.reload_incomplete() || !destination || !m_player_ptr || !m_chunk_manager_ptr) return Dimension_Transition::Result::Rejected;
    // Preserve internal IDs for saved portals/chunks/positions, even for /portal rift.
    const std::string name = destination->name;
    if (m_world_session.settings().dimension == name) return Dimension_Transition::Result::Completed;
    const bool death_return=death_return_pending();
    if(death_return&&(via_portal||name!="overworld"))return Dimension_Transition::Result::Rejected;
    const glm::vec3 departure = m_player_ptr->get_position();
    const Dimension_Info& source = get_dimension_info(dimension_from_name(m_world_session.settings().dimension));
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
    const bool restore_saved = !death_return && !via_portal && saved != m_dimension_positions.end();
    const glm::vec3 intended = death_return ?
        (m_world_session.settings().bed_respawn?Bed_Respawn::focus(*m_world_session.settings().bed_respawn):
          glm::vec3(8.f,float(destination->spawn_height),8.f)) :
        restore_saved ? saved->second :
        linked ? Portal_Link_Registry::entry_position(*linked) :
        destination->terrain == Terrain_Mode::End ? glm::vec3(8.f, 70.f, 8.f) : mapped;

    auto prepared=prepare_world_data(m_world_session.file(),name);
    if (!prepared) {
        LOG_ERROR("Dimension switch: invalid destination snapshot; source retained");
        return Dimension_Transition::Result::Rejected;
    }
    LOG_INFO("Dimension switch " + m_world_session.settings().dimension + " -> " + name + ": saving source");
    // Переносим лишь следующих питомцев у портала; стоящие на месте остаются в исходном мире.
    if(m_rail_carts.ridden())dismount_rail_cart(false);
    if(m_row_boats.ridden())dismount_row_boat(false);
    if(via_portal && m_mobs.is_riding())apply_mob_result(m_mobs.dismount(false,mob_view(),Mob_Blocked_Fn{}));
    // Commit the source WITH its pets. Only the destination checkpoint publishes the transfer.
    if (!save_world()) return Dimension_Transition::Result::Rejected;
    auto source_checkpoint=m_world_session.source_revision();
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
    m_world_session.start_dimension_reload(std::move(*source_checkpoint));
    m_minimap.reset();m_minimap_entities.clear();
    m_world_session.settings().dimension = name;
    m_expedition.change_dimension();
    m_player_ptr->set_position(intended);
    reload_world(m_generation_folder,std::move(*prepared));
    // Ограниченный стенд: отказ после настоящей смены владельцев,
    // но до публикации назначения. Без отладочного файла команд не работает.
    if (std::getenv("OPTICRAFT_CMDFILE"))
        if (const char* fail=std::getenv("OPTICRAFT_TEST_FAIL_DIMENSION_ATTACH"); fail && name==fail)
            throw std::runtime_error("Injected dimension attachment failure");
    // reload_world chooses a safe generated floor for new portals. Existing
    // anchors and admin jumps instead restore their exact recorded position.
    const glm::vec3 landing = (end_exit||(death_return&&!m_world_session.settings().bed_respawn)) ? m_spawn_position :
        (linked || restore_saved) ? intended : m_player_ptr->get_position();
    if(m_block_interaction_ptr)m_block_interaction_ptr->clear_coffer_gas();
    teleport_player(landing);
    m_pending_companion_landing=landing;
    m_mobs.place_portal_companions(m_pending_portal_companions,landing,*m_chunk_manager_ptr);
    const auto known_exit = linked ? std::optional<Portal_Transit::Site>{
        Portal_Transit::Site{linked->origin, linked->along_z, linked->end_portal}} : std::nullopt;
    m_portal_transit.begin_arrival(via_portal, known_exit);

    // При подтверждении прибытия обязаны сохранить план обратного прохода
    // вместе с позицией игрока, даже если его блоки ещё нельзя поставить.
    if (via_portal && !end_exit && !linked) {
        const bool end_portal = destination->terrain == Terrain_Mode::End;
        glm::vec3 front = m_camera_ptr->get_front();
        front.y = 0.f;
        const float len = glm::length(front);
        front = len > .001f ? front / len : glm::vec3(0.f, 0.f, -1.f);
        const glm::vec3 anchor = landing + front * 6.f;
        const auto origin = glm::ivec3(static_cast<int>(std::floor(anchor.x)),
            std::clamp(static_cast<int>(std::floor(landing.y)) - 1,
                       Config::world_min_y + (end_portal ? 1 : 0),
                       Config::world_max_y - (end_portal ? 0 : 4)),
            static_cast<int>(std::floor(anchor.z)));
        m_portal_transit.queue_return({origin, !end_portal && std::abs(front.x) > std::abs(front.z), end_portal},
                                      glm::ivec3(glm::floor(landing)));
    }
    m_world_session.finish_dimension_reload();
    // Same-world saves retain remaining time; an actual successful realm
    // attachment retires only the lift before the destination snapshot.
    m_player_ptr->effects().clear_updraft();
    if(death_return){
        // Destination owner resolves the bed against actual resident cells.
        // If the bounded search is still pending the destination checkpoint
        // preserves the same marker and resumes it on re-entry.
        begin_bed_or_spawn_respawn(false);
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Realm Respawn] Overworld attached");
    }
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
    return m_portal_links.remember_with_edit(m_world_session.settings().dimension, origin, along_z,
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
        m_portal_transit.finish_command();
        return true;
    }
    // The command should not fail simply because one neighbor is still streaming.
    // Reattempt on game ticks, after Chunk_Manager collects completed chunks.
    m_portal_transit.queue_command({at, along_z, type == "end"});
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
    return m_portal_links.remember_with_edit(m_world_session.settings().dimension, f.cell(1,0), along_z,
        false, [&] { return m_chunk_manager_ptr->set_structure_blocks_world(writes,changed); });
}

void Game::request_rift_lens() {
    if(!m_world_generator||m_world_generator->get_dimension_id()!=Dimension_Id::Overworld)return;
    if(!m_world_session.settings().rift_shrines){
        push_chat_message(tr("rift.lens.no_signal"));
        return;
    }
    auto& pending=m_rift_lens_request;
    if(pending.result.valid())return; // a repeated click never launches another worker
    const auto p=m_player_ptr->get_position();
    if(!std::isfinite(p.x)||!std::isfinite(p.z)||std::abs(p.x)>1.e7f||std::abs(p.z)>1.e7f)return;
    const int x=int(std::floor(p.x)),z=int(std::floor(p.z));
    const auto world=m_world_generator;
    try {
        auto result=std::async(std::launch::async,[world,x,z]{return world->locate_rift_shrine(x,z);});
        pending={world,m_world_session.generation(),std::move(result)};
    }catch(...){
        push_chat_message(tr("rift.lens.no_signal"));
        return;
    }
    push_chat_message(tr("rift.lens.seeking"));
}

void Game::poll_rift_lens() {
    auto& pending=m_rift_lens_request;
    if(!pending.result.valid()||pending.result.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    std::optional<glm::ivec3> entry;
    try {entry=pending.result.get();} catch(...) {}
    const bool current=pending.world&&m_world_generator==pending.world&&
        pending.generation==m_world_session.generation()&&m_player_ptr&&m_player_ptr->is_alive()&&
        !m_spectator&&m_game_mode==Game_Mode::Survival;
    pending.world.reset();
    if(!current)return;
    if(!entry){push_chat_message(tr("rift.lens.no_signal"));return;}
    const auto instruction=Rift_Lens_Guide::read(m_player_ptr->get_position(),*entry);
    if(instruction.nearby)push_chat_message(tr(instruction.key));
    else push_chat_message(tr("rift.lens.notice",{tr(instruction.key),std::to_string(instruction.distance)}));
    if(std::getenv("OPTICRAFT_CMDFILE"))try {
        LOG_INFO("[Rift Lens] Guided to "+std::to_string(entry->x)+" "+std::to_string(entry->y)+" "+
                 std::to_string(entry->z));
    }catch(...){}
}

// 12 side frames are mandatory; the four corners are optional (legacy 16-frame
// structures remain valid). Consume an eye only when its own frame was filled.
bool Game::insert_ender_eye(const glm::ivec3& clicked) {
    if(!m_chunk_manager_ptr) return false;
    auto read=[this](glm::ivec3 p){return portal_resident_block(*m_chunk_manager_ptr,p);};
    if(read(clicked)!=Block_Types::End_Portal_Frame) return false;
    const auto frame_meta=m_chunk_manager_ptr->get_block_meta_world(clicked.x,clicked.y,clicked.z);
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
        std::vector<uint8_t> metadata(writes.size(),0);
        metadata[0]=frame_meta; // preserve the last lens's facing in the same transaction
        if (!m_portal_links.remember_with_edit(m_world_session.settings().dimension, center, false, true,
                [&] { return m_chunk_manager_ptr->set_structure_blocks_world(writes,changed,nullptr,&metadata); })) return false;
        // Feedback must not turn a committed eye insertion into a failed action.
        try { push_chat_message("Rift portal activated"); } catch (const std::bad_alloc&) {}
        return true;
    }
    // Filling an existing solid frame does not remove support. Avoid the generic
    // command route, which can allocate in falling-block notification after commit.
    return m_chunk_manager_ptr->set_block_world(clicked.x,clicked.y,clicked.z,Block_Types::End_Portal_Frame_Filled,frame_meta);
}

// Legacy saves can have active portals created before portal_sites.txt existed.
// Search ONLY loaded chunks near the arrival position before constructing a new frame.
bool Game::reuse_loaded_portal(const Portal_Transit::Arrival& arrival) {
    if (!m_chunk_manager_ptr) return false;
    const glm::ivec3 landing = arrival.search_origin;
    const Block_Types target = arrival.site.end_portal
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
                else m_portal_links.remember({m_world_session.settings().dimension, cell, false, true});
                const Portal_Site* site = m_portal_links.nearest(m_world_session.settings().dimension,
                    static_cast<float>(cell.x), static_cast<float>(cell.z),
                    target == Block_Types::End_Portal, 4.f);
                if (!site) return false;
                const glm::vec3 entry = Portal_Link_Registry::entry_position(*site);
                teleport_player(entry);
                m_portal_transit.begin_arrival(true);
                return true;
            }
    }
    return false;
}

void Game::tick_portal_travel(float dt) {
    if (!m_player_ptr || !m_chunk_manager_ptr || m_rail_carts.ridden() || m_row_boats.ridden()) return;
    m_portal_transit.tick_cooldown(dt);
    if (const auto command = m_portal_transit.command(); command &&
            construct_portal_at(command->type(), command->origin, command->along_z)) {
        push_chat_message("Portal built: " + command->type());
        m_portal_transit.finish_command();
    }
    if (m_portal_transit.landing()) { m_portal_transit.renew_cooldown(); return; }
    if (const auto arrival = m_portal_transit.arrival()) {
        const auto& site = arrival->site;
        if (arrival->stage == Portal_Transit::Arrival_Stage::Verify_Exit) {
            const auto cell = site.origin + glm::ivec3(0, site.end_portal ? 0 : 1, 0);
            const auto b = portal_resident_block(*m_chunk_manager_ptr, cell);
            if (!b) return; // Выгруженный чанк не означает, что портал был сломан.
            const auto expected = site.end_portal ? Block_Types::End_Portal : Block_Types::Nether_Portal;
            if (*b != expected) {
                m_portal_links.forget({m_world_session.settings().dimension, site.origin, site.along_z, site.end_portal});
                int x = site.origin.x, z = site.origin.z;
                const int safe_y = m_world_generator->find_spawn_surface(x, z) + 2;
                const glm::vec3 safe{float(x), float(safe_y), float(z)};
                teleport_player(safe);
                m_portal_transit.queue_return({{x + 6, safe_y - 1, z}, false, site.end_portal},
                                              glm::ivec3(x, safe_y, z));
                m_portal_transit.wait_for_landing();
                return;
            }
            m_portal_transit.finish_arrival_work();
        } else if (m_portal_transit.build_due(dt)) {
            // При повторном запуске сперва пробуем переиспользовать активный
            // проход. Не снимаем план до подтверждения полной записи рамки.
            if (!reuse_loaded_portal(*arrival) && construct_portal_at(site.type(), site.origin, site.along_z)) {
                m_portal_transit.finish_arrival_work();
                if (std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO("Return portal: built at " + std::to_string(site.origin.x) + " " +
                             std::to_string(site.origin.y) + " " + std::to_string(site.origin.z));
            }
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
        m_portal_transit.outside_portal();
        return;
    }
    if (!m_portal_transit.can_enter()) {
        m_portal_transit.clear_contact();
        return;
    }
    if(m_portal_transit.first_contact())m_audio.play(Audio::Sound::Portal,glm::vec3(portal_cell)+glm::vec3(.5f),.8f,3);
    if (!m_portal_transit.integrate_contact(dt)) return;
    if (portal == Block_Types::Nether_Portal) remember_touched_nether_portal(portal_cell);
    const std::string source = m_world_session.settings().dimension;
    const std::string destination = portal == Block_Types::Nether_Portal
        ? (source == "nether" ? "overworld" : "nether")
        : (source == "end" ? "overworld" : "end");
    (void)switch_dimension(destination, true);
}
