#include "physics/Liquid_Physics.h"
#include "world/structures/Jungle_Shrine_Puzzle.h"
#include "entities/hostile/Hostile_Extras.h"
#include "entities/effects/Potion_Drink.h"
#include "world/crafting/Cocoa_Pods.h"
#include "world/fishing/Fishing_Habitat.h"
#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"
#include "world/structures/Beacon_Logic.h"

#include "core/game/Game_Copper_Events.h"
#include "core/game/World_Audio_Cues.h"
#include "entities/effects/Status_Effects.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "entities/player/Milk_Use.h"
#include "entities/player/Thorn_Crown.h"
#include "mobs/village/Golem_Assembly.h"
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
#include "world/blocks/Bed_Mechanics.h"
#include "world/blocks/Bed_Threat.h"
#include "world/fluids/Frost_Step.h"
#include "world/enchanting/Spark_Repair.h"
#include "world/enchanting/Enchant_Catalog.h"
#include "world/blocks/Record_Player.h"
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Copper_Wire_Shape.h"
#include "world/logic/Copper_Wire_Topology.h"
#include "world/decoration/Wall_Map_Drop.h"
#include "world/fluids/Liquid_Bucket.h"
#include "world/logic/Cauldron_Logic.h"
#include "world/logic/Copper_Gates.h"
#include "world/logic/Echo_Sensor.h"
#include "world/logic/Hopper.h"
#include "world/portals/Portal_Ignition.h"
#include "world/structures/End_Ship.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/matrix_transform.hpp>
#include <optional>
#include <random>
#include <string_view>
#include <utility>

void Game::sync_thorn_crown(bool pay_transition) {
    if (!m_player_ptr||!m_inventory_ptr) return;
    const bool equipped=m_inventory_ptr->get_armor_slot(0).type==Thorn_Crown::item;
    m_player_ptr->set_celestial_equipment(m_inventory_ptr->has_amulet(Block_Types::Sun_Halo),
        m_inventory_ptr->get_armor_slot(1).type == Block_Types::Moon_Mantle,
        m_inventory_ptr->has_amulet(Block_Types::Moon_Amulet));
    const bool changed=equipped!=m_player_ptr->wears_thorn_crown();
    const int hp=m_player_ptr->get_health();
    m_player_ptr->set_thorn_crown(equipped,pay_transition);
    if (changed&&pay_transition&&m_player_ptr->get_health()<hp) {
        try {m_audio.play(Audio::Sound::Hurt,{},.8f,4,true);}catch(...) {}
        if (std::getenv("OPTICRAFT_CMDFILE"))
            LOG_INFO("[Thorn Crown] "+std::to_string(hp)+" -> "+std::to_string(m_player_ptr->get_health()));
    }
}

void Game::tick_player_physics(float delta_time) {
    if(m_pending_bed_respawn){tick_pending_bed_respawn();return;}
    sync_thorn_crown();
    if(m_row_boats.ridden()||m_rail_carts.ridden()||m_mobs.is_riding())m_advancement_glide.reset();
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
    m_player_ptr->set_deep_breath_level(m_inventory_ptr->equipped_deep_breath());
    // Boot enchantment must be sampled before physics processes landing damage.
    m_player_ptr->set_feather_falling_level(m_inventory_ptr->get_armor_slot(3).enchant_feather_falling);
    m_player_ptr->set_tide_tread_level(m_game_mode==Game_Mode::Survival&&!m_spectator&&!m_mobs.is_riding()
        ?m_inventory_ptr->equipped_tide_tread():0);
    if (m_portal_transit.landing()) {
        const glm::vec3 landing = m_player_ptr->get_position();
        const int cx = static_cast<int>(std::floor(landing.x / Config::chunk_size));
        const int cy = static_cast<int>(std::floor((landing.y - 2.0f) / Config::chunk_height));
        const int cz = static_cast<int>(std::floor(landing.z / Config::chunk_size));
        // Do not simulate gravity against absent chunks on the first arrival frames.
        if (m_chunk_manager_ptr->get_chunk(cx, cy, cz)) m_portal_transit.landed();
        else m_player_ptr->reset_velocity();
    }
    const bool was_grounded=m_player_ptr->is_on_ground();
    const float prior_vertical_speed=m_player_ptr->get_velocity().y;
    const auto step_start=m_player_ptr->get_position();
    if (!m_portal_transit.landing()) {
        OC_ZONE("Gameplay::player update");
        constexpr int substeps = 3;
        for (int i=0; i<substeps; ++i) {
            m_player_ptr->set_movement_input(move, tick_look_front(), tick_look_right());
            m_player_ptr->update(delta_time / substeps, *m_chunk_manager_ptr);
            if (!m_player_ptr->is_alive()) break;
        }
    }

    const int frost=m_inventory_ptr->equipped_frost_step();
    if(frost>0&&m_game_mode==Game_Mode::Survival&&!m_spectator&&!m_portal_transit.landing()&&
       m_player_ptr->is_alive()&&m_player_ptr->is_on_ground()&&!m_player_ptr->is_flying()&&
       !m_player_ptr->is_in_liquid()&&!m_mobs.is_riding()){
        const auto p=glm::ivec3(glm::floor(m_player_ptr->get_position()-glm::vec3(0,.02f,0)));
        if(!m_frost_step_anchor||p!=*m_frost_step_anchor||frost!=m_frost_step_level){
            m_frost_step_anchor=p;m_frost_step_level=frost;
            Frost_Step::for_each(frost,[&](int x,int z){m_chunk_manager_ptr->freeze_surface_source(p+glm::ivec3(x,0,z));});
        }
    }else{m_frost_step_anchor.reset();m_frost_step_level=0;}

    const bool echo_move=!m_player_ptr->wears_moon_mantle()&&m_logic.has_echo_sensors()&&!m_portal_transit.landing()&&!m_spectator&&!m_mobs.is_riding();
    if(echo_move&&!was_grounded&&prior_vertical_speed<-1.6f&&m_player_ptr->is_alive()&&
       m_player_ptr->is_on_ground()&&!m_player_ptr->is_crouching()&&!m_player_ptr->is_flying()&&!m_player_ptr->is_in_liquid()){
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

    if(m_advancements.eligible(Advancements::Id::Rift_Glide)){
        const auto delta=m_player_ptr->get_position()-step_start;
        const bool continuous=was_gliding&&m_player_ptr->is_gliding()&&m_player_ptr->is_alive()&&
            !m_player_ptr->is_on_ground()&&!m_player_ptr->is_flying()&&!m_player_ptr->is_in_liquid()&&
            !m_portal_transit.landing()&&!m_world_session.transition().pending()&&
            m_game_mode==Game_Mode::Survival&&!m_spectator&&!m_mobs.is_riding();
        if(m_advancement_glide.observe(continuous,delta_time,delta.x,delta.z)){
            award_advancement(Advancements::Id::Rift_Glide);
            m_advancement_glide.reset();
        }
    }
    m_inventory_ptr->wear_airfoil(m_player_ptr->take_airfoil_wear());
    if(!was_gliding&&m_player_ptr->is_gliding()&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Airfoil] Deployed");
    if(was_gliding&&!m_player_ptr->is_gliding()&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Airfoil] Closed");

    // Топтание только после настоящего прыжка/падения. Обычный шаг, полёт Creative,
    // крадущийся игрок и перенос между измерениями грядки не повреждают.
    if (!m_portal_transit.landing() && m_game_mode==Game_Mode::Survival && !m_spectator && !m_mobs.is_riding() && m_crops_ptr) {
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
                    if (Crop_Manager::is_crop_block(crop) && !Cocoa_Pods::pod(crop) && m_dropped_items_ptr)
                        handle_crop_harvest(plant,crop);
                }
            }
            m_farming_air_seconds=0.f;
        }
    } else m_farming_air_seconds=0.f;
    if(m_player_ptr->get_health()<health_before)m_audio.play(Audio::Sound::Hurt,glm::vec3(0),.75f,4,true);
    // One normal death, even if checking a remote bed spans several steps.
    if (m_game_mode == Game_Mode::Survival && !m_player_ptr->is_alive()) {
        m_minimap.bind(dimension_data_file("waypoints"),m_world_session.settings().seed);
        m_minimap.add_waypoint(m_player_ptr->get_position(),true);
        m_fishing_line.reset();
        m_player_actions.reset_shield();
        start_player_respawn(false);
        if(m_pending_bed_respawn)return;
    }
    // Horse physics and seat updates share the fixed world step.
    apply_mob_result(m_mobs.update_frame(delta_time, mob_view(), mob_blocked_fn(), *m_chunk_manager_ptr,m_dropped_items_ptr.get()));

 }

namespace {
std::mt19937& fishing_rng() {
    // The existing fishing smoke harness can replay real probability draws.
    // The seed override is not read outside the explicitly diagnostic modes.
    static thread_local std::mt19937 rng([]{
        if(std::getenv("OPTICRAFT_CMDFILE")&&std::getenv("OPTICRAFT_FISHING_SMOKE")){
            if(const auto* value=std::getenv("OPTICRAFT_FISHING_SMOKE_SEED")){
                uint32_t seed=0;
                const auto* end=value+std::char_traits<char>::length(value);
                const auto parsed=std::from_chars(value,end,seed);
                if(parsed.ec==std::errc{}&&parsed.ptr==end)return seed;
            }
        }
        return uint32_t(std::random_device{}());
    }());
    return rng;
}
int active_lucky_float(Inventory& inventory,bool offhand) {
    // Borrow the active slot; copying a named rod every tick can allocate.
    const Item_Stack* rod=offhand?&inventory.offhand():
        inventory.get_panel_slot_mutable(static_cast<std::size_t>(inventory.get_selected_grid_index()));
    return rod&&rod->type==Block_Types::Fishing_Rod&&rod->count==1
        ?Lucky_Float::level_or_zero(Enchanting::level(*rod,Enchanting::Kind::Lucky_Float)):0;
}
std::optional<Fishing_Line::Cell> fishing_cell(const Chunk_Manager& world,glm::ivec3 p,
                                               std::optional<Block_Types> tile) {
    if(!tile)return {};
    const uint8_t meta=Waterlogged::medium(*tile)==Block_Types::Water?world.get_block_meta_world(p.x,p.y,p.z):0;
    return Fishing_Line::block_cell(Waterlogged::medium(*tile),meta);
}

}

void Game::use_fishing_rod(glm::vec3 eye,int slot) {
    if(!m_fishing_line){
        const int water_call=m_game_mode==Game_Mode::Survival
            ?m_inventory_ptr->fishing_rod_water_call(slot==Fishing_Line::offhand_slot):0;
        const int lucky_float=m_game_mode==Game_Mode::Survival
            ?active_lucky_float(*m_inventory_ptr,slot==Fishing_Line::offhand_slot):0;
        m_fishing_line=Fishing_Line::cast(eye,tick_action_front(),slot,water_call,lucky_float);
        if(std::getenv("OPTICRAFT_CMDFILE"))
            LOG_INFO(slot==Fishing_Line::offhand_slot?"[Fishing] Cast offhand":"[Fishing] Cast main");
        m_audio.play(Audio::Sound::Throw,eye,.5f,2,true);
        return;
    }
    if(!m_fishing_line->still_held(m_inventory_ptr->get_selected_index(),
                                   m_inventory_ptr->get_selected_block(),m_inventory_ptr->offhand().type,
                                   m_game_mode==Game_Mode::Survival
                                       ?m_inventory_ptr->fishing_rod_water_call(m_fishing_line->offhand()):0,
                                   m_game_mode==Game_Mode::Survival
                                       ?active_lucky_float(*m_inventory_ptr,m_fishing_line->offhand()):0)){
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
        const auto& world=*m_chunk_manager_ptr;
        const auto cell=m_fishing_line->water_cell;
        const auto sample=[&](glm::ivec3 p){return fishing_cell(world,p,inspect_block_at(p.x,p.y,p.z));};
        const auto surface=sample(cell),above=sample(cell+glm::ivec3{0,1,0});
        if(!surface||!surface->water||!above||above->water||above->solid){
            m_fishing_line.reset();return;
        }
        // Check at the bite AND at reel-in, so changing the water after the
        // bite cannot earn a treasure from a different kind of pool.
        const bool open=m_fishing_line->open_at_bite&&Fishing_Line::open_water(cell,sample);
        const auto raw_roll=std::uniform_int_distribution<unsigned>(0,99)(rng);
        const auto probability=Lucky_Float::loot_roll(raw_roll,m_fishing_line->lucky_float_level,open);
        const auto* gen=world.world_generator();
        const auto kind=gen&&(probability<Lucky_Float::first_junk||probability>=Lucky_Float::first_treasure)
            ?Fishing_Loot::habitat_at(*gen,cell):Fishing_Loot::Habitat::Inland;
        const auto type=Fishing_Loot::select(probability,rng(),open,kind);
        Item_Stack catch_item{type,1};
        if(type==Block_Types::Enchanted_Book){
            // Natural and Lucky Float treasure books share the same variant draw.
            const auto treasure=rng();
            catch_item.enchant_frost_step=Frost_Step::treasure_level(treasure);
            catch_item.enchant_mending=Spark_Repair::fishing_treasure(treasure)?1:0;
            if(!catch_item.enchant_frost_step&&!catch_item.enchant_mending)catch_item.enchant_durability=1;
        }
        try {
            if(!m_inventory_ptr->try_add_stack_exact(catch_item)){
                // Full inventory is not a lost catch: spawn it at the player.
                m_dropped_items_ptr->spawn(catch_item,eye,glm::vec3(0,.5f,0),.25f);
            }
        } catch(const std::bad_alloc&) { return; } // no XP or wear before the catch is placed
        m_inventory_ptr->add_xp(1+int(rng()%6u));
        if(Fish_Food::raw(type))award_advancement(Advancements::Id::Fish);
        if(other?m_inventory_ptr->damage_offhand(1):m_inventory_ptr->damage_selected_tool())
            m_audio.play(Audio::Sound::ToolBreak,eye,.8f,3,true);
        const auto localized=Fish_Food::label(type);
        push_chat_message(tr("fishing.caught",{localized?tr(localized):get_block_props(type).name}));
        if(std::getenv("OPTICRAFT_CMDFILE")){
            LOG_INFO("[Fishing] Catch: "+get_block_props(type).name);
            const bool smoke=std::getenv("OPTICRAFT_FISHING_SMOKE")!=nullptr;
            if(smoke||std::getenv("OPTICRAFT_FISHING_TRACE"))
                LOG_INFO(std::string(smoke?"[Fishing] Smoke loot: raw=":"[Fishing] Trace loot: raw=")+std::to_string(raw_roll)+
                    " mapped="+std::to_string(probability)+" open="+std::to_string(open)+
                    " rank="+std::to_string(m_fishing_line->lucky_float_level));
        }
    }
    m_fishing_line.reset();
    if(hooked)m_audio.play(Audio::Sound::Splash,position,.7f,3);
}

void Game::tick_fishing_line() {
    if(!m_fishing_line)return;
    if(m_spectator||!m_player_ptr->is_alive()||m_world_session.transition().pending()||
       !m_fishing_line->still_held(m_inventory_ptr->get_selected_index(),
                                   m_inventory_ptr->get_selected_block(),m_inventory_ptr->offhand().type,
                                   m_game_mode==Game_Mode::Survival
                                       ?m_inventory_ptr->fishing_rod_water_call(m_fishing_line->offhand()):0,
                                   m_game_mode==Game_Mode::Survival
                                       ?active_lucky_float(*m_inventory_ptr,m_fishing_line->offhand()):0)){
        m_fishing_line.reset();return;
    }
    const auto eye=tick_player_eye();
    if(m_fishing_line->phase==Fishing_Line::Phase::Item){
        if(!m_fishing_line->follow(eye,m_dropped_items_ptr->hooked_item_center(m_fishing_line->hooked_item)))
            m_fishing_line.reset();
        return;
    }
    auto& world=*m_chunk_manager_ptr;
    const auto sample=[&](glm::ivec3 p){return fishing_cell(world,p,inspect_block_at(p.x,p.y,p.z));};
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
    const bool open_to_rain=m_fishing_line->phase==Fishing_Line::Phase::Floating&&
        (m_fishing_line->age+1)%4==0&&m_world_session.settings().dimension=="overworld"&&
        m_weather.get_weather()==Weather::Rain&&
        world.precipitation_open_column(m_fishing_line->water_cell+glm::ivec3{0,1,0});
    const auto event=m_fishing_line->tick(eye,sample,wait,open_to_rain,trace);
    if(!event){m_fishing_line.reset();return;}
    if(std::getenv("OPTICRAFT_CMDFILE")){
        if(*event==Fishing_Line::Event::Landed)LOG_INFO("[Fishing] Float landed");
        if(*event==Fishing_Line::Event::Nibble)LOG_INFO("[Fishing] Bite");
        if(*event==Fishing_Line::Event::Item_Hooked)LOG_INFO("[Fishing] Hooked item");
        if (std::getenv("OPTICRAFT_FISHING_SMOKE") &&
            (*event==Fishing_Line::Event::Landed||*event==Fishing_Line::Event::Nibble||*event==Fishing_Line::Event::Missed))
            LOG_INFO("[Fishing] Smoke clock: tick="+std::to_string(m_fishing_line->age)+
                     " level="+std::to_string(m_fishing_line->water_call_level));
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
    // The natural inscription is authored, localized and not a generated
    // sidecar entry. Real player-written text still wins if it exists here.
    if(hit.block_type==Jungle_Shrine_Puzzle::clue_sign&&m_world_generator&&
       !m_sign_text.get(p)&&m_world_generator->jungle_shrine_clue_at(p.x,p.y,p.z)&&inspect_block_at(p.x,p.y,p.z)){
        m_block_interaction_ptr->cancel_actions();
        push_chat_message(tr("jungle_shrine.clue"));
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Jungle Shrine] Clue read");
        return true;
    }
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
            const std::array<Item_Stack,2> loot{{{f.drop(),1},f.item}};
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
    if(!m_item_frames.available()||m_mobs.is_riding()||m_world_session.transition().pending())return false;
    const bool hanging=held==B::Item_Frame||held==B::Wall_Art;
    if(m_item_frames.frames().empty()&&!hanging)return false;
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
            if(f.art){
                if(right&&held==k_filled_survey_map)return false; // keep map-in-hand viewing
                if(right&&held==B::Air){
                    if(m_item_frames.next_art(hit->index)&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Wall Art] Changed motif");
                }else if(left&&!right){
                    std::function<void()> emit;
                    if(m_game_mode==Game_Mode::Survival&&!m_dropped_items_ptr->prepare_mob_drop(at,{B::Wall_Art,1},emit))return true;
                    if(m_item_frames.erase(hit->index)){
                        if(emit)emit();
                        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Wall Art] Removed");
                    }
                }
                return true;
            }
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
                       if(item.type==k_filled_survey_map){
                           const auto cell=f.cell();
                           const auto drop=Wall_Map_Drop::in_front(f,inspect_block_at(cell.x,cell.y,cell.z));
                           return drop&&m_dropped_items_ptr->prepare_stack_batch(
                               std::span<const Item_Stack>(&item,1),drop->position,drop->velocity,
                               Config::dropped_item_pickup_delay,emit);
                       }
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
    if(!right||!hanging)return false;
    if(!block.hit)return true;
    const glm::ivec3 wall(block.block_x,block.block_y,block.block_z),cell(block.place_x,block.place_y,block.place_z);
    const auto side=Item_Frames::face(cell-wall);
    const auto& surface=get_block_props(block.block_type);
    if(!side||!surface.is_solid||surface.shape!=Block_Shape::None||
       inspect_block_at(cell.x,cell.y,cell.z)!=B::Air)return true;
    try{
        if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_item_frames.place(wall,*side,held==B::Wall_Art?1:0);})){
            m_audio.play(Audio::Sound::Cloth,glm::vec3(cell)+glm::vec3(.5f),.5f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(held==B::Wall_Art?"[Wall Art] Placed":"[Frame] Placed");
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
    if(!m_armor_stands.available()||m_mobs.is_riding()||m_world_session.transition().pending())return false;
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
    if(!m_row_boats.available()||m_mobs.is_riding()||m_rail_carts.ridden()||m_world_session.transition().pending())return false;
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
    if(!m_rail_carts.available()||m_mobs.is_riding()||m_world_session.transition().pending())return false;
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
                m_world_container.clear();m_block_interaction_ptr->cancel_actions();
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
    const auto result=try_assemble_guardian(head);
    if(result==Guardian_Assembly_Result::No_Match)return {};
    return result==Guardian_Assembly_Result::Assembled;
}

Game::Guardian_Assembly_Result Game::try_assemble_guardian(glm::ivec3 head,
        std::optional<glm::ivec3> dispenser){
    using B=Block_Types;
    using R=Guardian_Assembly_Result;
    if(m_world_session.settings().dimension!="overworld")return R::No_Match;
    bool waiting=false;
    const auto read=[&](glm::ivec3 p)->std::optional<B>{
        if(p.y<Config::world_min_y||p.y>Config::world_max_y)return {};
        auto b=inspect_block_at(p.x,p.y,p.z);
        waiting|=!b.has_value();
        return b;
    };
    const auto shape=Golem_Assembly::match(head,read);
    if(!shape)return dispenser&&waiting?R::Retry:R::No_Match;
    const auto blocked=[&](glm::ivec3 p){return m_player_ptr->intersects_block_aabb(p.x,p.y,p.z);};
    const auto support=[](B b){const auto& p=get_block_props(b);return p.is_solid&&p.shape==Block_Shape::None;};
    const bool snow=shape->kind==Golem_Assembly::Kind::Snow;
    std::optional<glm::ivec3> side;
    glm::vec3 pos=glm::vec3(shape->foot)+glm::vec3(.5f,0,.5f);
    if(!snow&&dispenser){
        Village_System::Golem dimensions;
        const auto shift=Golem_Assembly::side_offset(head,*dispenser,dimensions.width());
        if(shift!=glm::vec3(0.f)){side=dispenser;pos+=shift;}
    }
    waiting=false;
    if(!Golem_Assembly::room(*shape,read,support,blocked,side))return waiting?R::Retry:R::Blocked;
    if(m_mobs.mob_near(pos+glm::vec3(0,1.3f,0),1.4f))return R::Blocked;
    try {
        bool world_failed=false;
        const bool result=m_villages.assemble_golem(pos,snow,[&]{
            std::vector<std::pair<glm::ivec3,B>> writes;
            writes.reserve(shape->blocks().size());
            for(auto p:shape->blocks())writes.emplace_back(p,B::Air);
            std::vector<glm::ivec3> changed;
            world_failed=!m_chunk_manager_ptr->set_structure_blocks_world(writes,changed);
            return !world_failed;
        });
        if(result&&std::getenv("OPTICRAFT_CMDFILE"))try{
            if(dispenser)LOG_INFO(snow?"[Snow Guardian] Dispensed":"[Golem] Dispensed");
            else LOG_INFO(snow?"[Snow Guardian] Assembled":"[Golem] Assembled");
        }catch(...){}
        return result?R::Assembled:(world_failed?R::Retry:R::Blocked);
    } catch(const std::bad_alloc&) {return R::Retry;}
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

    const glm::ivec3 clicked{hit.block_x,hit.block_y,hit.block_z};
    const bool fill_clicked=!gathering&&item==B::Water_Bucket&&(Waterlogged::supports(shape)||Waterlogged::aquatic(hit.block_type));
    const glm::ivec3 cell=gathering||fill_clicked?clicked:glm::ivec3(hit.place_x,hit.place_y,hit.place_z);
    if(!gathering&&!fill_clicked&&cell==clicked)return false;
    const auto type=inspect_block_at(cell.x,cell.y,cell.z);
    if(!type)return false;
    const auto meta=chunks.get_block_meta_world(cell.x,cell.y,cell.z);
    const auto cell_shape=get_block_props(*type).shape;
    const auto plan=gathering?LB::collect(*type,meta,cell_shape)
        :LB::pour(item,*type,meta,m_world_session.settings().dimension=="nether",cell_shape);
    if(!plan)return fill_clicked; // protect a filled shape from a second pour

    // Strict single-cell commit owns recoverable lighting, fluid wakes, mesh
    // invalidation and chunk persistence. No callback runs if the bag is full.
    auto edit=[&]() noexcept {
        try {return plan->steam||chunks.set_plant_block_world(cell,plan->cell,plan->meta);}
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
        if(Waterlogged::medium(*b)!=B::Water)continue;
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
    const bool lifting=potion==B::Updraft_Draught;
    if(lifting&&
       (m_game_mode!=Game_Mode::Survival||m_spectator||m_pending_bed_respawn||
        m_world_session.transition().pending()||!m_chunk_manager_ptr||
        m_player_ptr->effects().updraft_remaining()>0.f||m_player_ptr->is_riding()||
        m_mobs.is_riding()||m_row_boats.ridden()||m_rail_carts.ridden()||
        m_player_ptr->is_flying()||m_player_ptr->is_gliding()||
        Liquid_Physics::sample(*m_chunk_manager_ptr,m_player_ptr->get_position(),
                               m_player_ptr->get_height()).body_in_liquid)){
        push_chat_message(tr("updraft.refused"));
        return false;
    }
    const bool consumed=Potion_Drink::consume(*m_player_ptr,potion,[&]{
        if(m_game_mode!=Game_Mode::Survival)return true;
        using R=Inventory::Exchange_Result;
        const auto changed=m_inventory_ptr->exchange_resources(potion,1,B::Empty_Flask,1,
            diagnostic_inventory_observer(),this,true);
        if(changed==R::Success)return true;
        if(changed!=R::Full)return false;
        std::function<void()> publish;
        if(!m_dropped_items_ptr->prepare_mob_drop(eye,{B::Empty_Flask,1},publish))return false;
        return m_inventory_ptr->use_selected_after_commit(potion,[&]{publish();return true;});
    },m_game_mode==Game_Mode::Survival);
    if(consumed&&lifting&&std::getenv("OPTICRAFT_CMDFILE"))try {
        LOG_INFO("[Updraft] Drank seconds=4");
    }catch(const std::bad_alloc&){}
    return consumed;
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
    const auto copper_input=m_logic.input_edit_scope();
    const Player_Actions::Input input{
        .seconds = delta_time, .tick = m_tick.current_tick(),
        .eye = tick_player_eye(), .forward = tick_action_front(),
        .survival = m_game_mode == Game_Mode::Survival, .spectator = m_spectator,
        .left_pressed = m_input_ptr->tick_mouse_button_pressed(0),
        .right_pressed = m_input_ptr->tick_mouse_button_pressed(1),
        .right_held = m_input_ptr->tick_mouse_button_held(1),
        .drop_request = m_input_ptr->tick_drop_request(),
    };
    auto& blocks = *m_block_interaction_ptr;
    auto& inventory = *m_inventory_ptr;
    const Player_Actions::Actor actor{*m_player_ptr, inventory, *m_dropped_items_ptr, m_audio};

    // Предметы и блоки соревнуются за один и тот же клик. Очерёдность важна:
    // табличка до щита, щит до оружия, вторичные эффекты блока до атаки.
    m_player_actions.drop(input, actor);
    const auto held = Player_Actions::read_held(input, actor.player, inventory);
    // An already-saved Challenge Seal is ordinary, transferable inventory.
    // Its right click cannot fall through to block, offhand or held-item use.
    if(held.usable&&held.type==Block_Types::Knight_Challenge_Seal&&(input.right_pressed||input.right_held)){
        m_player_actions.interrupt_use();
        m_player_actions.reset_shield();
        blocks.cancel_actions();
        if(input.right_pressed)try{
            push_chat_message(tr("challenge.retired"));
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Legacy Seal] No action");
        }catch(const std::bad_alloc&){}
        return;
    }
    // Contextual use of this main-hand item while mounted never leaks into
    // shield, feeding, block use, or the hold-to-use repeat path.
    if(held.usable&&held.type==Block_Types::Root_Guide&&m_mobs.riding_pig()&&
       (input.right_pressed||input.right_held)&&input.survival&&!input.spectator&&m_player_ptr->is_alive()){
        m_player_actions.interrupt_use();
        m_player_actions.reset_shield();
        blocks.cancel_actions();
        if(!input.right_pressed)return;
        const auto start=m_mobs.try_pig_boost(mob_view(),*m_chunk_manager_ptr,inventory);
        using Result=Mobs_Update::Pig_Boost_Start;
        if(start==Result::Accepted){
            m_audio.play(Audio::Sound::Pig,m_player_ptr->get_position(),.75f,2,true);
            push_chat_message(tr("pig_ride.boost"));
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Pig boost] Accepted");
        }else if(start==Result::Need_Carrot){
            push_chat_message(tr("pig_ride.boost_need_carrot"));
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Pig boost] No carrot");
        }else if(start==Result::Busy&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Pig boost] Already active");
        return;
    }
    if (try_priority_world_action(input, held)) return;
    if (m_player_actions.step_shield(input, held, inventory, blocks)) return;
    if (try_flask_or_rod(input, held)) return;
    if (try_festival_light(input, held)) return;
    // The focused NPC interaction wins over eating this one selected item;
    // apples used away from an unobstructed cursed resident still eat normally.
    if(held.usable&&held.type==Block_Types::Golden_Apple&&(input.right_pressed||input.right_held)&&
       !input.spectator&&m_player_ptr->is_alive()&&!m_mobs.is_riding()&&m_world_session.settings().dimension=="overworld"){
        const float v=m_villages.aim(input.eye,input.forward,Config::player_attack_reach);
        if(v>=0.f&&m_villages.aim_is_cursed()){
            const float mob=m_mobs.aim(input.eye,input.forward);
            const auto obstruction=Raycast::cast(input.eye,input.forward,Config::player_attack_reach,*m_chunk_manager_ptr);
            if((mob<0.f||v<=mob)&&(!obstruction.hit||v<=obstruction.distance)){
                m_player_actions.interrupt_use();
                blocks.cancel_actions();
                if(input.right_pressed){
                    std::string feedback;
                    (void)m_villages.use_cure_apple(inventory,input.survival,feedback);
                    if(!feedback.empty())push_chat_message(feedback);
                }
                return;
            }
        }
    }
    if (m_player_actions.step_held_item(input, held, actor, blocks, m_mobs.is_riding(),
        [this](Block_Types potion, glm::vec3 eye) { return consume_brew_potion(potion, eye); })) return;

    blocks.set_place_block(inventory.get_selected_block());
    const float mob_distance = m_mobs.aim(input.eye, input.forward);
    const float villager_distance = m_world_session.settings().dimension == "overworld"
        ? m_villages.aim(input.eye, input.forward, Config::player_attack_reach) : -1.f;
    const bool village_target = villager_distance >= 0 && (mob_distance < 0 || villager_distance <= mob_distance);
    const float entity_distance = village_target ? villager_distance : mob_distance;
    if (try_world_tool(input, held, entity_distance)) return;
    if (!resolve_block_action(input, held, entity_distance)) return;
    if (!apply_block_action_effects()) return;
    m_player_actions.step_block_audio(delta_time, m_audio, blocks);

    const auto portal_item = try_portal_action(input);
    const bool holding_egg = m_player_actions.try_spawn_egg(input, held.usable, actor, *m_chunk_manager_ptr,
        m_mobs, [this](const std::string& text) { push_chat_message(text); });
    m_player_actions.apply_tool_impulse(input, actor);
    resolve_actor_action(input, entity_distance, village_target, held.projectile, holding_egg, portal_item);
    publish_block_action_requests();
}

bool Game::try_priority_world_action(const Player_Actions::Input& input,const Player_Actions::Held& hand) {
    using B = Block_Types;
    const auto held = hand.type;
    const bool usable = hand.usable, pressed = input.right_pressed;
    const auto eye = input.eye;
    if(usable&&pressed&&held==k_filled_survey_map&&!m_rail_carts.ridden()&&!m_row_boats.ridden()&&
       use_item_frame(eye,input.forward,held,true,false)){
        m_player_actions.reset_shield();m_block_interaction_ptr->cancel_actions();return true;
    }
    if(usable&&pressed&&(held==k_blank_survey_map||held==k_filled_survey_map)&&use_survey_map())return true;
    if(usable && pressed && use_sign(eye,input.forward))return true;
    if(usable && pressed && (held==k_draft_book||held==k_signed_book)){
        const auto hit=Raycast::cast(eye,input.forward,5.f,*m_chunk_manager_ptr);
        // Interactive world blocks retain priority while a book is held.
        if((!hit.hit||(hit.block_type!=Block_Types::Lectern&&hit.block_type!=Block_Types::Scribe_Shelf&&!std::as_const(*m_chunk_manager_ptr).get_block_entity(hit.block_x,hit.block_y,hit.block_z)))&&open_book())return true;
    }
    if(m_rail_carts.ridden()||m_row_boats.ridden()){
        m_player_actions.reset_shield();m_block_interaction_ptr->cancel_actions();return true;
    }
    if(usable&&(pressed||input.left_pressed)&&
       use_item_frame(eye,input.forward,held,pressed,input.left_pressed)){
        m_player_actions.reset_shield();m_block_interaction_ptr->cancel_actions();return true;
    }
    if(usable&&(pressed||input.left_pressed)&&
       use_armor_stand(eye,input.forward,held,pressed,input.left_pressed)){
        m_player_actions.reset_shield();m_block_interaction_ptr->cancel_actions();return true;
    }
    if(usable&&(pressed||input.left_pressed)&&
       use_row_boat(eye,input.forward,held,pressed,input.left_pressed)){
        m_player_actions.reset_shield();m_block_interaction_ptr->cancel_actions();return true;
    }
    if(usable&&(pressed||input.left_pressed)&&
       use_rail_cart(eye,input.forward,held,pressed,input.left_pressed)){
        m_player_actions.reset_shield();m_block_interaction_ptr->cancel_actions();return true;
    }
    return false;
}

bool Game::try_festival_light(const Player_Actions::Input& input,const Player_Actions::Held& hand) {
    namespace F=Festival_Light;
    using B=Block_Types;
    if(!hand.usable||!input.right_pressed||!std::isfinite(input.forward.y)||
       input.forward.y<F::min_upward_aim)return false;
    F::Tone tone{};
    switch(hand.type){
        case B::Amber_Festival_Light:tone=F::Tone::Amber;break;
        case B::Azure_Festival_Light:tone=F::Tone::Azure;break;
        case B::Ruby_Festival_Light:tone=F::Tone::Ruby;break;
        default:return false;
    }
    if(m_mobs.is_riding()||m_player_ptr->is_gliding())return true;
    m_block_interaction_ptr->cancel_actions();
    m_player_actions.interrupt_use();
    const auto origin=input.eye+glm::vec3(0,.20f,0);
    const auto& chunks=std::as_const(*m_chunk_manager_ptr);
    auto outcome=F::Result::Aborted;
    try{
        outcome=m_festival_lights.launch(tone,origin,input.tick,[&](glm::vec3 start){
            return F::clear_column(start,Config::world_min_y,Config::world_max_y,[&](int x,int y,int z){
                const auto c=chunks.get_chunk_coords_for_world(x,y,z);
                return chunks.is_chunk_loaded(c.x,c.y,c.z)&&chunks.get_loaded_block_world(x,y,z)==B::Air;
            });
        },[&]{
            return m_inventory_ptr->use_selected_after_commit(hand.type,[]() noexcept {return true;});
        });
        if(outcome==F::Result::Launched){
            m_audio.play(Audio::Sound::Cloth,origin,.36f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(std::string("[Festival] Launch ")+F::tone_name(tone));
        }else if(outcome==F::Result::Blocked){
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Festival] Blocked");
            push_chat_message(tr("festival.blocked"));
        }else if(outcome==F::Result::Busy){
            push_chat_message(tr("festival.busy"));
        }
    }catch(...){}
    return true;
}

bool Game::try_flask_or_rod(const Player_Actions::Input& input,const Player_Actions::Held& hand) {
    using B = Block_Types;
    const auto held = hand.type;
    const int slot = hand.slot;
    const bool usable = hand.usable, pressed = input.right_pressed;
    const auto eye = input.eye;
    bool flask_targets_container=false;
    if(usable&&pressed&&(held==B::Empty_Flask||held==B::Water_Flask)){
        const auto hit=Raycast::cast(eye,input.forward,5.f,*m_chunk_manager_ptr);
        if(hit.hit&&hit.block_type==Cauldron_Logic::block&&use_cauldron_at({hit.block_x,hit.block_y,hit.block_z},held)){
            m_block_interaction_ptr->cancel_actions();return true;
        }
        flask_targets_container=hit.hit&&block_entity_type_for(hit.block_type)!=Block_Entity_Type::None&&
            !m_input_ptr->is_key_held(GLFW_KEY_LEFT_SHIFT)&&!m_input_ptr->is_key_held(GLFW_KEY_RIGHT_SHIFT);
    }
    if(usable&&pressed&&held==B::Empty_Flask&&!flask_targets_container){
        m_block_interaction_ptr->cancel_actions();
        try{
            if(fill_brewing_flask(eye,input.forward)){
                m_audio.play(Audio::Sound::Splash,eye,.48f,2,true);
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Brewing] Filled water flask");
            }
        }catch(const std::bad_alloc&){}
        return true;
    }
    if(usable&&pressed&&held==B::Fishing_Rod){
        m_block_interaction_ptr->cancel_actions();
        use_fishing_rod(eye,m_fishing_line&&m_fishing_line->offhand()
                            ?Fishing_Line::offhand_slot:slot);
        return true;
    }
    return false;
}

bool Game::try_rift_watch(const Player_Actions::Input& input,float entity_distance){
    namespace R=Rift_Watch;
    auto& chunks=*m_chunk_manager_ptr;
    const auto hit=Raycast::cast(input.eye,input.forward,R::reach,chunks);
    if(hit.hit&&block_entity_type_for(hit.block_type)!=Block_Entity_Type::None)return false;
    if(entity_distance>=0.f&&(!hit.hit||entity_distance<hit.distance))return false;
    m_block_interaction_ptr->cancel_actions();
    const auto feedback=[&](const char* key,const char* trace){
        try{push_chat_message(tr(key));if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(trace);}
        catch(const std::bad_alloc&){}
    };
    const auto& dim=m_world_session.settings().dimension;
    if(!input.survival||input.spectator||dim!="end"||m_world_session.transition().pending()||m_portal_transit.landing()||
       !m_player_ptr->is_alive()||m_mobs.is_riding()||!m_player_ptr->is_on_ground()||m_player_ptr->is_flying()||m_player_ptr->is_in_liquid()){
        feedback("rift_watch.wrong_mode","[Rift Watch] Wrong mode or movement");return true;
    }
    const auto pos=m_player_ptr->get_position();
    if(m_portal_links.nearest(dim,pos.x,pos.z,true,R::keep_return_clear)){
        feedback("rift_watch.keep_return_clear","[Rift Watch] Keep return clear");return true;
    }
    if(!hit.hit||!R::ground(hit.block_type)||hit.place_x!=hit.block_x||hit.place_y!=hit.block_y+1||hit.place_z!=hit.block_z){
        feedback("rift_watch.need_ground","[Rift Watch] Need Rift ground top face");return true;
    }
    R::Admission result=R::Admission::No_Arena;
    const bool used=m_inventory_ptr->use_selected_after_commit(R::sigil,[&]{
        result=m_mobs.begin_rift_watch(pos,{hit.block_x,hit.block_y,hit.block_z},chunks);
        return result==R::Admission::Started;
    });
    if(used){
        feedback("rift_watch.started","[Rift Watch] Started");
        try{m_audio.play(Audio::Sound::Crystal,pos,.85f,3);}catch(const std::bad_alloc&){}
    }else if(result==R::Admission::Busy)feedback("rift_watch.active","[Rift Watch] Existing Watch");
    else feedback("rift_watch.no_arena","[Rift Watch] No open arena");
    return true;
}

bool Game::try_world_tool(const Player_Actions::Input& input,const Player_Actions::Held& hand,float entity_distance) {
    const auto held = hand.type;
    const auto eye = input.eye;
    const bool usable = hand.usable, pressed = input.right_pressed;
    if(usable&&pressed&&held==Rift_Watch::sigil&&try_rift_watch(input,entity_distance))return true;
    if(usable&&pressed&&!m_mobs.is_riding()&&m_mobs.has_held_leads()){
        const auto hit=Raycast::cast(eye,input.forward,5.f,*m_chunk_manager_ptr);
        if(hit.hit&&(entity_distance<0.f||hit.distance<=entity_distance)&&get_block_props(hit.block_type).shape==Block_Shape::Fence&&
           inspect_block_at(hit.block_x,hit.block_y,hit.block_z)==hit.block_type&&
           m_mobs.use_lead_post({hit.block_x,hit.block_y,hit.block_z})){
            m_block_interaction_ptr->cancel_actions();
            m_audio.play(Audio::Sound::Cloth,glm::vec3(hit.block_x,hit.block_y,hit.block_z)+glm::vec3(.5f),.6f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Lead] Tied to fence");
            return true;
        }
    }
    if(usable&&pressed&&use_liquid_bucket(eye,input.forward,held,entity_distance)){
        m_block_interaction_ptr->cancel_actions();
        return true;
    }
    return false;
}

bool Game::resolve_block_action(const Player_Actions::Input& input,const Player_Actions::Held& hand,float entity_distance) {
    const auto held = hand.type;
    const auto eye = input.eye;
    const float delta_time = input.seconds;
    const bool usable = hand.usable, pressed = input.right_pressed;
    bool unused_secondary_click=false;
    const bool equip_crown=usable&&pressed&&held==Thorn_Crown::item;
    const bool offhand_fishing=usable&&pressed&&!m_mobs.is_riding()&&
        Fishing_Line::can_use_offhand(held,get_block_props(held).tool_type,m_inventory_ptr->offhand().type);
    { OC_ZONE("Gameplay::block interaction"); m_block_interaction_ptr->update(
        delta_time,
        eye,
        input.forward,
        *m_input_ptr,
        *m_player_ptr,
        *m_chunk_manager_ptr,
        *m_renderer_ptr,
        *m_inventory_ptr,
        *m_dropped_items_ptr,
        entity_distance,
        [this](glm::ivec3 p){return assemble_guardian(p);},
        (offhand_fishing||equip_crown)?&unused_secondary_click:nullptr,&m_logic
    ); }
    if(const auto vent=m_block_interaction_ptr->take_coffer_vent()){
        auto& chunks=*m_chunk_manager_ptr;
        const auto visible=[&](glm::vec3 a,glm::vec3 b){
            return Hostile_Extras::clear_segment(a,b,[&](glm::ivec3 p){
                const auto key=chunks.get_chunk_coords_for_world(p.x,p.y,p.z);
                return chunks.is_chunk_loaded(key.x,key.y,key.z)&&
                    !get_block_props(chunks.get_block_world(p.x,p.y,p.z)).is_solid;
            });
        };
        const auto feet=m_player_ptr->get_position();
        const float r=Config::player_width*.5f;
        if(Coffer_Gas::reaches(vent->origin,feet-glm::vec3(r,0,r),
               feet+glm::vec3(r,m_player_ptr->get_height(),r),visible))
            m_player_ptr->take_damage(Coffer_Gas::damage);
        try{
            const Potion_Info pulse{Status_Effect::Instant_Damage,0.f,0};
            m_mobs.splash_potion(vent->origin,Coffer_Gas::radius,pulse,visible,m_dropped_items_ptr.get(),Coffer_Gas::damage);
            if(m_world_session.settings().dimension=="overworld")
                m_villages.splash_potion(vent->origin,Coffer_Gas::radius,pulse,visible,Coffer_Gas::damage);
            m_audio.play(Audio::Sound::Potion,vent->origin,.65f,3);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rift Coffer] Gas pulse");
        }catch(const std::bad_alloc&){}
    }
    // Publish mandatory secondary effects before unrelated player actions.
    if (!flush_broken_block_effects()) return false;
    if (unused_secondary_click&&equip_crown) {
        m_block_interaction_ptr->cancel_actions();
        if (m_inventory_ptr->equip_selected_headwear(Thorn_Crown::item)) sync_thorn_crown();
        return false;
    }
    if(unused_secondary_click){
        m_block_interaction_ptr->cancel_actions();
        use_fishing_rod(eye,Fishing_Line::offhand_slot);
        return false;
    }
    return true;
}

bool Game::apply_block_action_effects() {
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
        const auto deny=[&](const char* reason,const char* label){
            push_chat_message(tr(label));
            if(std::getenv("OPTICRAFT_CMDFILE"))try{
                LOG_INFO(std::string("[Bed Respawn] Denied reason=")+reason);
            }catch(...){}
        };
        const auto loaded=inspect_block_at(bed->x,bed->y,bed->z);
        if(!loaded){deny("unavailable","bed.spawn_unavailable");return false;}
        const auto meta=m_chunk_manager_ptr->get_block_meta_world(bed->x,bed->y,bed->z);
        const auto other=Bed_Mechanics::companion(*bed,meta);
        const auto other_type=inspect_block_at(other.x,other.y,other.z);
        if(!Bed_Mechanics::is_bed(*loaded)||!other_type||*other_type!=*loaded||
           !Bed_Mechanics::paired(meta,m_chunk_manager_ptr->get_block_meta_world(other.x,other.y,other.z))){
            deny("incomplete","bed.incomplete");
        }else if(m_world_session.settings().dimension!="overworld"||m_day_night_cycle.is_frozen()){
            deny("dimension","bed.overworld_only");
        }else if(m_day_night_cycle.get_normalized_time()<0.50f){
            deny("day","bed.night_only");
        }else{
            const auto anchor=Bed_Respawn::from_half(*bed,meta);
            const bool personal=m_game_mode==Game_Mode::Survival&&!m_spectator&&m_player_ptr->is_alive();
            bool changed=false;
            if(personal){
                const auto p=probe_bed_respawn(anchor);
                if(p.state!=Bed_Respawn::State::Safe){
                    deny(p.state==Bed_Respawn::State::Unavailable?"unavailable":"unsafe",
                         p.state==Bed_Respawn::State::Unavailable?"bed.spawn_unavailable":"bed.spawn_unsafe");
                    return false;
                }
                // Check the loaded threat before either the anchor or the
                // clock changes. Both halves use the same head, even with a wall.
                const auto hostiles=m_mobs.hostile_positions();
                const auto resident=[this](glm::ivec3 cell){
                    return inspect_block_at(cell.x,cell.y,cell.z).has_value();
                };
                if(Bed_Threat::nearby(Bed_Respawn::focus(anchor),hostiles,resident)){
                    deny("monsters","bed.monsters_nearby");
                    return false;
                }
                changed=m_world_session.settings().bed_respawn!=anchor;
                m_world_session.settings().bed_respawn=anchor;
            }
            // Same sleep/night skip and morning cue, once the bed interaction has committed.
            m_day_night_cycle.set_day_count(m_day_night_cycle.get_day_count()+1);
            m_day_night_cycle.set_normalized_time(0.02f);
            m_world_session.settings().day_count=m_day_night_cycle.get_day_count();
            m_world_session.settings().day_time=m_day_night_cycle.get_normalized_time();
            m_audio.play(Audio::Sound::Click,glm::vec3(*bed)+glm::vec3(.5f),.65f,2);
            push_chat_message(tr("bed.good_morning"));
            if(changed)push_chat_message(tr("bed.spawn_set"));
            if(std::getenv("OPTICRAFT_CMDFILE"))try{
                if(personal)LOG_INFO(std::string("[Bed Respawn] Bind half=")+(Bed_Mechanics::is_head(meta)?"head":"foot")+
                    " head="+std::to_string(anchor.x)+","+std::to_string(anchor.y)+","+std::to_string(anchor.z)+
                    " facing="+std::to_string(anchor.facing));
                else LOG_INFO("[Bed Respawn] SleepWithoutBind mode=creative");
            }catch(...){}
        }
    }
    return true;
}

Block_Types Game::try_portal_action(const Player_Actions::Input& input) {
    const auto eye = input.eye;
    // Survival-compatible manual portal activation (commands remain debug shortcuts).
    // The interaction code ignores items as placeable blocks, so these clicks do not
    // interfere with ordinary block placing or portal raycast physics.
    const Block_Types portal_item = m_inventory_ptr->get_selected_block();
    if (input.right_pressed && m_player_ptr->is_alive() && !m_spectator &&
        !m_block_interaction_ptr->is_entity_targeted()) {
        if (Portal_Ignition::is_ignition_item(portal_item)) {
            const Raycast_Hit hit = Raycast::cast(eye, input.forward, 6.0f,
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
            const Raycast_Hit hit = Raycast::cast(eye, input.forward, 6.0f,
                                                 *m_chunk_manager_ptr);
            if (hit.hit && hit.block_type == Block_Types::End_Portal_Frame) {
                const glm::ivec3 at{hit.block_x,hit.block_y,hit.block_z};
                if(m_inventory_ptr->use_selected_after_commit(portal_item,[&]{return insert_ender_eye(at);})) {
                    m_audio.play(Audio::Sound::Portal,glm::vec3(at),.7f,3);
                    if(std::getenv("OPTICRAFT_CMDFILE"))try{
                        LOG_INFO("[Rift Lens] Charged frame at "+std::to_string(at.x)+" "+
                                 std::to_string(at.y)+" "+std::to_string(at.z));
                    }catch(...){}
                }
            } else if ((!hit.hit || (hit.block_type!=Block_Types::End_Portal_Frame_Filled &&
                       hit.block_type!=Block_Types::End_Portal && hit.block_type!=Block_Types::Anchor_Vault &&
                       block_entity_type_for(hit.block_type)==Block_Entity_Type::None)) &&
                       m_game_mode==Game_Mode::Survival&&m_inventory_ptr->has_selected_resource(portal_item)) {
                request_rift_lens();
            }
        }
    }
    return portal_item;
}

void Game::resolve_actor_action(const Player_Actions::Input& input,float entity_distance,bool village_target,bool holding_projectile,bool holding_egg,Block_Types portal_item) {
    const auto eye = input.eye;
    const float delta_time = input.seconds;
    // Взаимодействие с животными: кормление, посадка, удар. Логика — в Mobs_Update::interact. /
    Mob_Interact_Input mob_input;
    mob_input.delta_time = delta_time;
    mob_input.eye = eye;
    mob_input.look_dir = input.forward;
    mob_input.block_targets_entity = m_block_interaction_ptr->is_entity_targeted();
    mob_input.right_click = input.right_pressed && !holding_projectile && !holding_egg && !Portal_Ignition::is_ignition_item(portal_item) && portal_item!=Block_Types::Eye_Of_Ender;
    mob_input.left_click = input.left_pressed && m_player_actions.attack_available(input.tick);
    mob_input.sword_sweep_ready = mob_input.left_click && m_player_ptr->is_on_ground() &&
        !m_player_ptr->is_flying() && !m_player_ptr->is_gliding() && !m_player_ptr->is_in_liquid() &&
        !m_input_ptr->get_tick_movement_input().sprint && !m_mobs.is_riding() && !m_portal_transit.landing();
    mob_input.survival = m_game_mode == Game_Mode::Survival;
    mob_input.held_block = m_inventory_ptr->get_selected_block();
    mob_input.held_stack = mob_input.held_block==Block_Types::Mob_Name_Tag
        ? m_inventory_ptr->get_hotbar_slot(static_cast<size_t>(m_inventory_ptr->get_selected_index()))
        : m_inventory_ptr->get_selected_stack();
    if(mob_input.left_click&&mob_input.block_targets_entity&&entity_distance>=0.f&&
       mob_input.survival&&!input.spectator&&m_player_ptr->is_alive()){
        const auto pulse_count=Melee_Ember::pulses(Enchanting::level(mob_input.held_stack,Enchanting::Kind::Blade_Ember));
        if(pulse_count&&mob_input.held_stack.type==mob_input.held_block&&wide_swing_sword(mob_input.held_stack))
            mob_input.melee_ignition={m_chunk_manager_ptr.get(),
                m_world_session.settings().dimension=="overworld"&&m_weather.get_weather()==Weather::Rain,pulse_count};
    }
    mob_input.inventory = m_inventory_ptr.get();
    mob_input.world = m_chunk_manager_ptr.get();
    mob_input.player = mob_view();
    mob_input.blocked = mob_blocked_fn();
    mob_input.chat = [this](const std::string& text) { push_chat_message(text); };
    const bool halo_punch=mob_input.left_click && mob_input.block_targets_entity &&
        entity_distance>=0 && mob_input.survival && mob_input.held_block==Block_Types::Air &&
        m_player_ptr->wears_sun_halo();
    if (mob_input.left_click && mob_input.block_targets_entity && entity_distance >= 0) {
        const auto& props = get_block_props(mob_input.held_block);
        const double seconds = village_target ? 0.55 :
            (mob_input.survival && props.attack_damage > 0 && props.attack_cooldown >= 0 ? props.attack_cooldown : Config::player_attack_cooldown);
        if(village_target)m_audio.play(Audio::Sound::Hit,eye+input.forward*entity_distance,.65f,3);
        m_player_actions.start_attack(input.tick, seconds);
    }
    bool landed_halo_punch=false;
    if(village_target && mob_input.block_targets_entity) {
        std::string feedback;
        if(mob_input.right_click&&!input.spectator&&m_player_ptr->is_alive()&&
           mob_input.held_block==Block_Types::Shears){
            const auto mask=m_villages.use_snow_guardian_shears(*m_inventory_ptr,mob_input.survival,
                *m_dropped_items_ptr,feedback);
            if(mask!=Village_System::Mask_Result::No_Target){
                m_block_interaction_ptr->cancel_actions();
                if(mask==Village_System::Mask_Result::Broke_Tool)
                    m_audio.play(Audio::Sound::ToolBreak,mob_input.player.position,.8f,3);
                if(!feedback.empty())push_chat_message(feedback);
                return;
            }
        }
        const bool was_trading = m_villages.trade_open();
        const bool used=m_villages.interact(mob_input.right_click,mob_input.left_click,
            mob_input.player.position,mob_input.held_stack,mob_input.survival,feedback,0.f,{},
            &m_player_ptr->effects(),mob_input.melee_ignition);
        if (!was_trading && m_villages.trade_open()) m_ui_actions.reset_session();
        if(used) {
            m_block_interaction_ptr->cancel_actions();
            if(!feedback.empty())push_chat_message(feedback);
        }
        landed_halo_punch=halo_punch&&used;
    } else {
        const auto result=m_mobs.interact(mob_input,*m_dropped_items_ptr);
        // Этот флаг ставится только после попадания обычной атакой в Survival.
        landed_halo_punch=halo_punch&&result.damage_held_tool;
        apply_mob_result(result);
    }
    if (landed_halo_punch) m_player_ptr->take_damage(1);
}

void Game::publish_block_action_requests() {
    using B = Block_Types;
    // Медная логика: ПКМ по рычагу/кнопке/повторителю и только что поставленный узел.
    if (auto touched = m_block_interaction_ptr->take_copper_logic_interact()) {
        m_tick.events().emit(Copper_Interact{*touched});
    }
    if (auto placed = m_block_interaction_ptr->take_copper_logic_placed()) {
        m_tick.events().emit(Copper_Placed{*placed});
    }

    if (m_block_interaction_ptr->has_container_open_request()) {
        const glm::ivec3 pos = m_block_interaction_ptr->consume_container_open_request();
        if(m_chunk_manager_ptr->get_block_world(pos.x,pos.y,pos.z)==B::Anchor_Vault){
            if(m_spectator)return;
            if(!m_anchor_vault_ready){push_chat_message(tr("anchor_vault.unavailable"));return;}
            const auto cc=m_chunk_manager_ptr->get_chunk_coords_for_world(pos.x,pos.y,pos.z);
            const auto* chunk=m_chunk_manager_ptr->get_chunk(cc.x,cc.y,cc.z);
            if(!chunk)return;
            m_inventory_ptr->retry_container_return();
            if(!recover_detached_container_cursor()||m_inventory_ptr->has_pending_container_return()){
                push_chat_message(tr("anchor_vault.recover_cursor"));
                return;
            }
            m_block_interaction_ptr->cancel_actions();
            m_ui_actions.reset_session();
            m_container_session.open(m_anchor_vault);
            m_world_container.bind_personal_anchor(pos,chunk->get_instance_id());
            m_audio.play(Audio::Sound::Crystal,glm::vec3(pos)+glm::vec3(.5f),.55f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Anchor Vault] Opened at "+
                std::to_string(pos.x)+" "+std::to_string(pos.y)+" "+std::to_string(pos.z));
            return;
        }
        if (Block_Entity* entity = m_chunk_manager_ptr->get_block_entity(pos.x, pos.y, pos.z)) {
            if(entity->type==Block_Entity_Type::Lectern){use_lectern(pos,*entity);return;}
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
                    const auto before=Record_Player::comparator_output(*entity);
                    const bool eject=entity->slots.size()==1&&!entity->slots[0].is_empty();
                    const bool done=Record_Player::interact(*entity,m_inventory_ptr->get_selected_stack(),
                        [&](Block_Types type,auto commit){return m_inventory_ptr->use_selected_after_commit(type,commit);},
                        [&](const Item_Stack& disc){return m_inventory_ptr->try_add_stack_exact(disc);});
                    if(done){
                        bool audible=false;
                        const auto world=make_chunk_world(*m_chunk_manager_ptr);
                        if(eject)m_ambience.stop_record_at(m_audio,pos);
                        const auto selection=eject
                            ?Record_Player::advance(*entity,m_chunk_manager_ptr->record_playlist_chest(pos),false)
                            :Record_Player::Playlist_Advance{};
                        if(before!=Record_Player::comparator_output(*entity))m_logic.notify_chest_signal(world,pos);
                        if(selection.swapped)m_logic.notify_chest_signal(world,pos+glm::ivec3{0,1,0});
                        if(!eject||selection.started){
                            const int track=Record_Player::track(entity->slots[0].type);
                            if (track >= 0) audible = m_ambience.play_record(m_audio, pos, unsigned(track), glm::vec3(pos)+glm::vec3(.5f));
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
            const auto selection = World_Container_Binding::resolve(*m_chunk_manager_ptr, pos, *entity);
            entity = selection.primary;
            m_container_session.open(*entity);
            m_world_container.bind(selection);
            // This is a visit, not an inventory predicate: previously
            // looted old-world sites remain eligible.
            if(m_advancements.eligible(Advancements::Id::Rift_Expedition)&&
               m_game_mode==Game_Mode::Survival&&!m_spectator&&m_player_ptr->is_alive()&&
               m_world_generator&&m_world_generator->get_dimension_id()==Dimension_Id::End&&
               entity->type==Block_Entity_Type::Chest){
                try {
                    using Site=Rift_Advancement::Site;
                    const auto kind=m_world_generator->rift_chest_kind(pos.x,pos.y,pos.z);
                    const auto site=kind==End_Ship::hold_kind?Site::Ship_Hold:
                        !kind&&m_world_generator->end_city_chest_at(pos.x,pos.y,pos.z)?Site::City_Treasury:Site::None;
                    const auto sec=m_chunk_manager_ptr->get_chunk_coords_for_world(pos.x,pos.y-1,pos.z);
                    const auto deck=m_chunk_manager_ptr->is_chunk_loaded(sec.x,sec.y,sec.z)?
                        m_chunk_manager_ptr->get_block_world(pos.x,pos.y-1,pos.z):B::Air;
                    const auto chest=m_chunk_manager_ptr->get_block_world(pos.x,pos.y,pos.z);
                    if(Rift_Advancement::visit(true,true,false,true,m_container_session.is_open(),chest,deck,site))
                        award_advancement(Advancements::Id::Rift_Expedition);
                }catch(const std::bad_alloc&){} // optional badge must not block chest access
            }
            if (entity->type == Block_Entity_Type::Signal_Chest && !m_spectator) {
                const auto peer = selection.paired && selection.paired->type == entity->type
                    ? selection.peer : std::nullopt;
                m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr), selection.anchor, peer);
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
            if(std::exchange(event.release_stone_borer,false)){
                // The edit already committed. An absent landing cell, model
                // or spawn budget cannot stall saving or replay the hatch.
                try{(void)m_mobs.release_stone_borer(event.position,chunks);}catch(...){}
            }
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


std::string Game::get_game_mode_name() const {
    if (m_spectator) return "SPECTATOR";
    return m_game_mode == Game_Mode::Survival ? "SURVIVAL" : "CREATIVE";
}

void Game::apply_game_mode(Game_Mode mode, bool spectator) {
    if(m_pending_bed_respawn)finish_player_respawn(m_spawn_position,"unavailable",m_pending_bed_respawn->explicit_command);
    m_advancement_glide.reset();
    if(m_rail_carts.ridden())dismount_rail_cart(true);
    if(m_row_boats.ridden())dismount_row_boat(false);
    m_player_actions.reset_shield();
    const bool survival = mode == Game_Mode::Survival;
    if(!survival){m_player_burn.clear();m_player_ptr->effects().clear_updraft();}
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
    if(m_spectator&&m_container_session.get_type()==Block_Entity_Type::Anchor_Vault)close_container();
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
void Game::teleport_player(const glm::vec3& pos) {
    if(m_pending_bed_respawn)finish_player_respawn(m_spawn_position,"unavailable",m_pending_bed_respawn->explicit_command);
    m_advancement_glide.reset();
    if(m_rail_carts.ridden())dismount_rail_cart(false);
    if(m_row_boats.ridden())dismount_row_boat(false);
    m_player_actions.reset_shield();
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
    if(!find_dimension_info(dim))return false;if(dim==m_world_session.settings().dimension){out=m_minimap.waypoints();return true;}
    Minimap other;const std::string suffix=dim=="overworld"?"":"_"+dim;
    other.bind(m_world_session.file().get_path().parent_path()/("waypoints"+suffix+".txt"),m_world_session.settings().seed);out=other.waypoints();return true;
}
Minimap& Game::minimap_for_commands(){m_minimap.bind(dimension_data_file("waypoints"),m_world_session.settings().seed);return m_minimap;}

Bed_Respawn::Result Game::probe_bed_respawn(Bed_Respawn::Anchor anchor) const {
    using B=Block_Types;
    return Bed_Respawn::resolve(anchor,[&](glm::ivec3 p)->std::optional<Bed_Respawn::Cell>{
        const auto at=inspect_block_at(p.x,p.y,p.z);
        if(!at)return {};
        const auto& props=get_block_props(*at);
        const bool foundation=props.is_solid&&*at!=B::Cactus;
        const bool full_support=foundation&&props.shape==Block_Shape::None;
        const bool clear=*at==B::Air;
        return Bed_Respawn::Cell{*at,m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z),
                                Bed_Mechanics::is_bed(*at),clear,full_support,foundation};
    },[&](glm::vec3 p){return !m_player_ptr->check_collision(p,*m_chunk_manager_ptr);});
}

void Game::finish_player_respawn(glm::vec3 position,const char* result,bool explicit_command) {
    m_pending_bed_respawn.reset();
    m_player_burn.clear();
    m_player_ptr->respawn(position);
    reset_audio_world();
    if(!explicit_command)m_audio.play(Audio::Sound::Death,{},.8f,4,true);
    reset_player_interpolation();
    if(!simulation_owns_view())
        m_camera_ptr->set_position(position+glm::vec3(0.f,m_player_ptr->get_eye_height(),0.f));
    m_chunk_manager_ptr->update_player_position(position.x,position.y,position.z);
    m_block_interaction_ptr->cancel_actions();
    const std::string_view why=result;
    if(why=="broken")push_chat_message(tr("bed.spawn_missing"));
    else if(why=="blocked")push_chat_message(tr("bed.spawn_blocked"));
    else if(why=="unavailable")push_chat_message(tr("bed.spawn_unavailable"));
    if(std::getenv("OPTICRAFT_CMDFILE"))try {
        LOG_INFO(std::string("[Bed Respawn] death=")+(explicit_command?"command":"natural")+
                 " result="+result+" x="+std::to_string(position.x)+
                 " y="+std::to_string(position.y)+" z="+std::to_string(position.z));
    }catch(...){}
}

void Game::start_player_respawn(bool explicit_command) {
    // Both real death and the existing explicit death commit here once,
    // before a bed probe, any special chest close, or Stone Oath release.
    const bool committed=m_game_mode==Game_Mode::Survival&&!m_spectator&&m_inventory_ptr&&
       (explicit_command||!m_player_ptr->is_alive());
    if(committed){
        const auto owned=m_inventory_ptr->retire_fading_items_after_death();
        const auto cursor=m_container_session.retire_fading_cursor_after_death();
        if(owned||cursor){
            m_inventory_drag_origin=-1;
            m_ui_actions.reset_session();
            if(std::getenv("OPTICRAFT_CMDFILE"))try {
                LOG_INFO("[Fading Trace] Death vanished owned="+std::to_string(owned)+
                         " cursor="+std::to_string(cursor));
            }catch(const std::bad_alloc&){}
        }
    }
    if(!explicit_command){
        const auto type=m_container_session.get_type();
        if(type==Block_Entity_Type::Signal_Chest)
            m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),std::nullopt);
        if(type==Block_Entity_Type::Signal_Chest||type==Block_Entity_Type::Anchor_Vault)close_container();
    }
    if(committed&&m_dropped_items_ptr){
        const auto result=m_inventory_ptr->release_bound_armor_after_death({
            this,[](void* owner,std::span<const Item_Stack> stacks,std::function<void()>& commit){
                auto& game=*static_cast<Game*>(owner);
                // Existing atomic death-drop owner stages the RNG and
                // publishes once. This transfers gear, never awards XP.
                return game.m_dropped_items_ptr->prepare_mob_rewards(
                    game.m_player_ptr->get_position(),stacks,0,commit);
            }});
        if(result.retained||result.bag||result.dropped)try{
            if(result.retained)push_chat_message(tr("enchant.stone_oath.retained"));
            if(std::getenv("OPTICRAFT_CMDFILE"))
                LOG_INFO("[Stone Oath] Death release bag="+std::to_string(result.bag)+
                         " dropped="+std::to_string(result.dropped)+" retained="+std::to_string(result.retained));
        }catch(const std::bad_alloc&){}
    }
    auto& settings=m_world_session.settings();
    m_player_burn.clear();
    if(m_game_mode!=Game_Mode::Survival||m_spectator||settings.dimension!="overworld"||
       m_world_session.transition().pending()||!settings.bed_respawn){
        finish_player_respawn(m_spawn_position,"spawn",explicit_command);
        return;
    }
    if(m_mobs.is_riding())apply_mob_result(m_mobs.dismount(false,mob_view(),Mob_Blocked_Fn{}));
    if(is_container_open()){
        if(m_container_session.get_type()==Block_Entity_Type::Signal_Chest)
            m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),std::nullopt);
        close_container();
    }
    const auto anchor=*settings.bed_respawn;
    const auto target=probe_bed_respawn(anchor);
    using S=Bed_Respawn::State;
    if(target.state==S::Safe){finish_player_respawn(target.pos,"bed",explicit_command);return;}
    if(target.state==S::Broken){
        settings.bed_respawn.reset();
        finish_player_respawn(m_spawn_position,"broken",explicit_command);return;
    }
    if(target.state==S::Blocked){finish_player_respawn(m_spawn_position,"blocked",explicit_command);return;}
    // One bounded wait on the normal streaming owner. The dead body remains
    // exactly where it died; a never-resident or obstructed location isn't used.
    if(explicit_command)m_player_ptr->mark_explicit_death();
    // An autosave/quit during the wait must not keep transient effects
    // that the ordinary completed death path would already have lost.
    m_player_ptr->clear_consumable_effects();
    m_player_actions.reset_shield();
    m_fishing_line.reset();
    m_player_ptr->reset_velocity();
    m_pending_bed_respawn=Pending_Bed_Respawn{anchor,Bed_Respawn::wait_ticks,explicit_command};
    const auto center=Bed_Respawn::focus(anchor);
    m_chunk_manager_ptr->update_player_position(center.x,center.y,center.z);
    m_block_interaction_ptr->cancel_actions();
    push_chat_message(tr("bed.spawn_loading"));
    if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Bed Respawn] Waiting for bed sections");}catch(...){}
}

void Game::tick_pending_bed_respawn() {
    const auto pending=*m_pending_bed_respawn;
    auto& settings=m_world_session.settings();
    if(settings.dimension!="overworld"||settings.bed_respawn!=pending.anchor||m_world_session.transition().pending()){
        finish_player_respawn(m_spawn_position,"unavailable",pending.explicit_command);return;
    }
    const auto target=probe_bed_respawn(pending.anchor);
    using S=Bed_Respawn::State;
    if(target.state==S::Safe){finish_player_respawn(target.pos,"bed",pending.explicit_command);return;}
    if(target.state==S::Broken){
        settings.bed_respawn.reset();
        finish_player_respawn(m_spawn_position,"broken",pending.explicit_command);return;
    }
    if(target.state==S::Blocked){finish_player_respawn(m_spawn_position,"blocked",pending.explicit_command);return;}
    if(--m_pending_bed_respawn->remaining==0)
        finish_player_respawn(m_spawn_position,"unavailable",pending.explicit_command);
}

void Game::kill_player() {
    if(m_pending_bed_respawn)return;
    if(m_rail_carts.ridden())dismount_rail_cart(false);
    if(m_row_boats.ridden())dismount_row_boat(false);
    m_expedition.break_continuity();
    m_minimap.bind(dimension_data_file("waypoints"),m_world_session.settings().seed);
    m_minimap.add_waypoint(m_player_ptr->get_position(),true);
    start_player_respawn(true);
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

std::optional<Block_Types> Game::inspect_block_at(int x,int y,int z) const {
    if(!m_chunk_manager_ptr||y<Config::world_min_y||y>Config::world_max_y)return {};
    const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(x,y,z);
    if(!m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z))return {};
    return m_chunk_manager_ptr->get_block_world(x,y,z);
}

uint8_t Game::inspect_block_meta_at(int x,int y,int z) const{
    return m_chunk_manager_ptr?m_chunk_manager_ptr->get_block_meta_world(x,y,z):0;
}

std::optional<uint8_t> Game::inspect_wire_flat_arms_at(int x,int y,int z) const{
    using B=Block_Types;
    const glm::ivec3 p{x,y,z},up{0,1,0};
    if(inspect_block_at(x,y,z)!=B::Copper_Wire)return {};
    const auto raw=inspect_block_meta_at(x,y,z);
    if(raw&7u)return {}; // Java floor-wire properties do not describe wall mounts.
    // Don't report a fabricated dot/cross when surrounding topology is unloaded.
    for(const auto d:Copper_Wire_Topology::cardinal)
        for(int dy:{-1,0,1}){
            const auto q=p+d+glm::ivec3(0,dy,0);
            if(q.y>=Config::world_min_y&&q.y<=Config::world_max_y&&
               !inspect_block_at(q.x,q.y,q.z))return {};
        }
    for(const auto q:{p-up,p+up})
        if(q.y>=Config::world_min_y&&q.y<=Config::world_max_y&&
           !inspect_block_at(q.x,q.y,q.z))return {};
    const auto read=[&](glm::ivec3 q){return inspect_block_at(q.x,q.y,q.z).value_or(B::Air);};
    const auto meta=[&](glm::ivec3 q){return inspect_block_meta_at(q.x,q.y,q.z);};
    const auto shape=Copper_Wire_Shape::decode(wire_shape_meta(raw,p,read,meta));
    if(shape.mount||shape.rises)return {};
    return shape.arms;
}

bool Game::set_block_at(int x, int y, int z, Block_Types type, uint8_t meta) {
    const glm::ivec3 position{x,y,z};
    const auto previous=m_chunk_manager_ptr->get_block_world(x,y,z);
    const bool cuts=type!=Block_Types::Tension_Thread&&previous==Block_Types::Tension_Thread;
    const auto old_meta=cuts?m_chunk_manager_ptr->get_block_meta_world(x,y,z):uint8_t(0);
    const bool ok=m_logic.apply_command_edit(make_chunk_world(*m_chunk_manager_ptr),position,type,
        [&]{return m_chunk_manager_ptr->set_block_world(x,y,z,type,meta);});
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
    } else if(kind==Crop_Kind::Beetroot){
        if(mature)drop(Block_Types::Beetroot,1);
        drop(Block_Types::Beetroot_Seeds,mature?roll(1,4):1);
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
