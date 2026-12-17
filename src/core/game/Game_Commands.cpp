#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"

#include "commands/Command_System.h"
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
#include "world/structures/Dungeon_Layout.h"
#include "world/structures/Dungeon_Loot.h"
#include "world/structures/Fortress_Layout.h"
#include "world/structures/Fortress_Loot.h"
#include "world/structures/Mine_Layout.h"
#include "world/structures/Mine_Loot.h"
#include "world/structures/Ocean_Layout.h"
#include "world/structures/Ocean_Loot.h"
#include "world/structures/Temple_Layout.h"
#include "world/structures/Temple_Loot.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/matrix_transform.hpp>
#include <optional>
#include <string_view>
#include <utility>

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

bool Game::detonate(const glm::ivec3& center, float radius, float max_damage) {
    if(!m_block_interaction_ptr->explode(center,radius,*m_chunk_manager_ptr,*m_dropped_items_ptr,
                                         m_tnt,m_falling_blocks,m_tick.current_tick()))return false;
    m_audio.play(Audio::Sound::Boom,glm::vec3(center)+glm::vec3(.5f),1.f,5);
    const glm::vec3 c = glm::vec3(center) + glm::vec3(0.5f);
    if(m_logic.has_echo_sensors())try{
        const auto world=make_chunk_world(*m_chunk_manager_ptr);
        m_logic.notify_blast_vibration(world,center);
    }catch(const std::bad_alloc&){}
    const float reach = radius * 2.0f;
    m_mobs.damage_in_radius(c,reach,max_damage,*m_dropped_items_ptr);
    const float d = glm::distance(m_player_ptr->get_position(), c);
    if (m_game_mode==Game_Mode::Survival && !m_spectator && d < reach) {
        m_player_ptr->take_damage(static_cast<int>(std::ceil(max_damage * (1.0f - d / reach))));
    }
    return true;
}
