#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"

#include "commands/Command_System.h"
#include "entities/effects/Environment_Damage.h"
#include "entities/effects/Player_Blast_Motion.h"
#include "entities/hostile/Hostile_Extras.h"
#include "world/decoration/Armor_Stand_Blast.h"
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

bool Game::detonate(const glm::ivec3& center, float radius, float max_damage,Blast_Source source) {
    const glm::vec3 c=glm::vec3(center)+glm::vec3(.5f);
    const float reach=radius*2.f;
    glm::vec3 motion{};
    unsigned exposure=0;
    int strongest=0;
    const auto feet=m_player_ptr->get_position();
    const bool eligible=(source==Blast_Source::Stock_Queued||source==Blast_Source::Bed)&&m_game_mode==Game_Mode::Survival&&
        !m_spectator&&!m_portal_transit.landing()&&!m_world_session.transition().pending()&&
        m_player_ptr->is_alive()&&!m_player_ptr->is_riding()&&!m_player_ptr->is_flying()&&
        !m_player_ptr->is_gliding()&&Player_Blast_Motion::close_enough(feet,c,reach);
    if(eligible&&Environment_Damage::resident_block(*m_chunk_manager_ptr,center.x,center.y,center.z)){
        // Read cover before the existing block transaction, including walls it
        // might subsequently remove. This changes only the new motion.
        const auto clear=[&](glm::ivec3 p){
            if(p==center)return true; // the actual loaded source owns its cell
            const auto b=Environment_Damage::resident_block(*m_chunk_manager_ptr,p.x,p.y,p.z);
            return b&&!get_block_props(*b).is_solid;
        };
        const float height=m_player_ptr->get_height();
        for(float sample:{.35f,.8f})
            exposure+=Hostile_Extras::clear_segment(c,feet+glm::vec3(0.f,height*sample,0.f),clear)?1u:0u;
        if(exposure){
            strongest=m_inventory_ptr->strongest_shock_ward();
            motion=Player_Blast_Motion::launch(feet,c,reach,exposure,strongest,m_player_ptr->is_on_ground());
        }
    }
    Armor_Stand_Blast::Selection exposed_stands;
    if(max_damage>0.f&&!m_armor_stands.stands().empty()&&
       Environment_Damage::resident_block(*m_chunk_manager_ptr,center.x,center.y,center.z)){
        exposed_stands=Armor_Stand_Blast::select(m_armor_stands,c,reach,[&](glm::ivec3 p){
            if(p==center)return true;
            const auto b=Environment_Damage::resident_block(*m_chunk_manager_ptr,p.x,p.y,p.z);
            return b&&!get_block_props(*b).is_solid;
        });
    }
    const bool terrain=source!=Blast_Source::Mob||game_rule(World_Game_Rules::Rule::Mob_Griefing);
    if(!terrain&&!Environment_Damage::resident_block(*m_chunk_manager_ptr,center.x,center.y,center.z))return false;
    if(terrain&&!m_block_interaction_ptr->explode(center,radius,*m_chunk_manager_ptr,*m_dropped_items_ptr,
                                         m_tnt,m_falling_blocks,m_tick.current_tick(),source==Blast_Source::Bed))return false;
    Armor_Stand_Blast::commit(m_armor_stands,exposed_stands,*m_dropped_items_ptr);
    m_audio.play(Audio::Sound::Boom,glm::vec3(center)+glm::vec3(.5f),1.f,5);
    if(m_logic.has_echo_sensors())try{
        const auto world=make_chunk_world(*m_chunk_manager_ptr);
        m_logic.notify_blast_vibration(world,center);
    }catch(const std::bad_alloc&){}
    m_mobs.damage_in_radius(c,reach,max_damage,*m_dropped_items_ptr,false,nullptr,game_rule(World_Game_Rules::Rule::Mob_Loot),m_chunk_manager_ptr.get());
    const float d = glm::distance(m_player_ptr->get_position(), c);
    if (m_game_mode==Game_Mode::Survival && !m_spectator && d < reach) {
        const int raw=static_cast<int>(std::ceil(max_damage*(1.0f-d/reach)));
        const int points=m_inventory_ptr->armor_ward_points(Armor_Wards::Source::Blast);
        const int damage=Armor_Wards::mitigate_round_up(raw,points);
        const int before=m_player_ptr->get_health();
        if(damage)m_player_ptr->take_damage(damage);
        if(raw>0&&std::getenv("OPTICRAFT_CMDFILE"))try{
            LOG_INFO("[Armor Ward] blast raw="+std::to_string(raw)+" damage="+std::to_string(damage)+
                     " points="+std::to_string(points)+" hp="+std::to_string(before)+"->"+std::to_string(m_player_ptr->get_health()));
        }catch(...){}
        if(eligible&&raw>0){
            const auto moved=m_player_ptr->apply_blast_motion(motion);
            if(std::getenv("OPTICRAFT_CMDFILE"))try{
                if(glm::dot(moved,moved)>0.f)
                    LOG_INFO("[Blast Motion] rank="+std::to_string(strongest)+" exposure="+std::to_string(exposure)+
                             " x="+std::to_string(moved.x)+" y="+std::to_string(moved.y)+" z="+std::to_string(moved.z));
                else LOG_INFO("[Blast Motion] Skipped exposure="+std::to_string(exposure));
            }catch(...){}
        }
    }
    return true;
}
