#include "world/blocks/Mining_Work.h"
#include "world/storage/Hardcore_Death.h"
#include "entities/effects/Sprint_Hit.h"
#include "entities/items/Entity_Recovery.h"
#include "world/portals/Fire_Charge.h"
#include "mobs/Fauna_Egg_Items.h"
#include "mobs/Spawner_Rules.h"
#include "world/decoration/Precipitation_Climate.h"
#include "world/blocks/Snow_Layers.h"
#include "physics/Liquid_Physics.h"
#include "world/structures/Jungle_Shrine_Puzzle.h"
#include "entities/hostile/Hostile_Extras.h"
#include "entities/effects/Potion_Drink.h"
#include "world/crafting/Cocoa_Pods.h"
#include "world/fishing/Fishing_Habitat.h"
#include "world/fishing/Fishing_Catch.h"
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
#include "world/crafting/Leather_Wash.h"
#include "world/crafting/Banner_Wash.h"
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
    if(tick_death_return())return;
    sync_thorn_crown();
    if(m_row_boats.ridden()||m_rail_carts.ridden()||m_mobs.is_riding())m_advancement_glide.reset();
    m_player_ptr->tick_absorption(); // once per simulation step, including vehicle ticks
    const int health_before=m_player_ptr->get_health();
    auto move = m_tick_player_actions && !is_container_open() && !m_mobs.is_riding()
        ? m_input_ptr->get_tick_movement_input() : Input_Manager::Move_Input{};
    if(!m_player_ptr->is_alive()&&m_row_boats.ridden())dismount_row_boat(false);
    if(!m_row_boats.boats().empty()){
        refresh_row_boat_residents(true);
        m_row_boats.tick(m_player_ptr->get_position(),move.forward,move.strafe,
            [this](glm::ivec3 p){return boat_cell(p);},[this](glm::vec3 p){return boat_rider_fits(p);},
            [this](std::span<const glm::ivec3> leaves){
                try{
                    std::vector<std::pair<glm::ivec3,Block_Types>> writes,loot;
                    writes.reserve(leaves.size());loot.reserve(leaves.size());
                    for(auto p:leaves){
                        const auto current=inspect_block_at(p.x,p.y,p.z);
                        if(!current||*current!=Lily_Pad::block||
                           m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z)!=0)return false;
                        writes.emplace_back(p,Block_Types::Water);
                        loot.emplace_back(p,Lily_Pad::block);
                    }
                    std::function<void()> drops;
                    if(m_game_mode==Game_Mode::Survival&&
                       !m_dropped_items_ptr->prepare_piston_drops(loot,drops))return false;
                    std::vector<glm::ivec3> changed;
                    if(!m_chunk_manager_ptr->set_structure_blocks_world(writes,changed))return false;
                    if(drops)drops();
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Cleared lily pads "+std::to_string(leaves.size()));
                    return true;
                }catch(const std::bad_alloc&){return false;}
            },[this](uint64_t id,glm::vec3 seat,float heading){return boat_resident_fits(id,seat,heading);},
            [this](uint64_t id,glm::vec3 seat,float heading){return boat_animal_fits(id,seat,heading);});
        refresh_row_boat_residents(false);
        // A dry impact has a physical owner until both occupants can exit and
        // material drops have been reserved. Retry a blocked exit on a later tick.
        for(size_t i=m_row_boats.boats().size();i>0;--i){
            const size_t index=i-1;
            const auto& boat=m_row_boats.boats()[index];
            if(!boat.pending_impact)continue;
            const auto p=boat.position;
            if(!boat_cell(glm::ivec3(glm::floor(p))))continue;
            std::function<void()> publish;
            if(game_rule(World_Game_Rules::Rule::Entity_Drops)){
                const std::array<Item_Stack,2> debris{{{Row_Boats::crash_planks,3},{Block_Types::Stick,2}}};
                if(!m_dropped_items_ptr->prepare_mob_rewards(p,debris,0,publish))continue;
            }
            if(m_row_boats.player_rides(index)){
                const auto seat=Row_Boats::player_seat(boat);
                if(boat_rider_fits(seat))m_player_ptr->set_position(seat);
                dismount_row_boat(true);
                if(m_row_boats.player_rides(index))continue;
            }
            if(!release_row_boat_resident(index)||!m_row_boats.erase(index))continue;
            if(publish)publish();
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Hard landing");
        }
        if(const auto* b=m_row_boats.ridden()){
            const auto seat=Row_Boats::player_seat(*b);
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
        refresh_rail_cart_residents(true);
        m_rail_carts.tick(before,{move.forward,move.strafe,walk},[&](glm::ivec3 at){
            return inspect_block_at(at.x,at.y,at.z);
        },[&](glm::ivec3 at){return m_chunk_manager_ptr->get_block_meta_world(at.x,at.y,at.z);},
        [this](uint64_t id,glm::vec3 seat,unsigned heading){
            const auto* resident=m_villages.boat_resident(id);
            return m_row_boats.available()&&resident&&resident->aboard()&&
                boat_resident_fits(id,seat,Rail_Carts::resident_heading(heading));
        },[this](uint64_t id,glm::vec3 seat,unsigned heading){return rail_animal_fits(id,seat,heading);},
        [this](glm::vec3 seat){return boat_rider_fits(seat);});
        refresh_rail_cart_residents(false);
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
        if(m_pending_bed_respawn||death_return_pending())return;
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
    if(m_fishing_line->phase==Fishing_Line::Phase::Living){
        if(m_mobs.reel_fishing_living(m_fishing_line->hooked_living,eye,Fishing_Line::max_range,*m_chunk_manager_ptr)||
           (m_world_session.settings().dimension=="overworld"&&
            m_villages.reel_fishing_living(m_fishing_line->hooked_living,eye,Fishing_Line::max_range,*m_chunk_manager_ptr))){
            if(m_game_mode==Game_Mode::Survival&&
               (other?m_inventory_ptr->damage_offhand(5):m_inventory_ptr->damage_selected_tool(5)))
                m_audio.play(Audio::Sound::ToolBreak,eye,.8f,3,true);
            else m_audio.play(Audio::Sound::Throw,eye,.45f,2,true);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Fishing] Reeled living x="+std::to_string(m_fishing_line->position.x)+
                " z="+std::to_string(m_fishing_line->position.z));
        }
        m_fishing_line.reset();return;
    }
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
    if(m_fishing_line->phase==Fishing_Line::Phase::Grounded){
        const auto& world=*m_chunk_manager_ptr;
        const auto sample=[&](glm::ivec3 p){return fishing_cell(world,p,inspect_block_at(p.x,p.y,p.z));};
        if(m_fishing_line->grounded_at(eye,sample)){
            const bool broken=m_game_mode==Game_Mode::Survival&&
                (other?m_inventory_ptr->damage_offhand(2):m_inventory_ptr->damage_selected_tool(2));
            m_audio.play(broken?Audio::Sound::ToolBreak:Audio::Sound::Throw,eye,.6f,3,true);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Fishing] Reel grounded");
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
        const auto catch_item=Fishing_Loot::materialize(type,Fishing_Loot::group(probability,open),
            Fishing_Loot::needs_quality(type)?rng():0u);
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
    if(m_fishing_line->phase==Fishing_Line::Phase::Living){
        auto center=m_mobs.hooked_living_center(m_fishing_line->hooked_living,eye,Fishing_Line::max_range,*m_chunk_manager_ptr);
        if(!center&&m_world_session.settings().dimension=="overworld")
            center=m_villages.hooked_living_center(m_fishing_line->hooked_living,eye,Fishing_Line::max_range,*m_chunk_manager_ptr);
        if(!m_fishing_line->follow(eye,center))m_fishing_line.reset();
        return;
    }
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
        auto item=m_dropped_items_ptr->trace_fishing_item(start,travel,cap);
        if(item){
            // Keep the existing fine ray guard against expanded item bounds
            // reaching through a solid corner.
            const auto delta=item->center-start;
            if(Raycast::cast(start,delta,glm::length(delta),world).hit)item.reset();
        }
        const auto living=m_mobs.trace_fishing_living(start,travel,item?item->time:cap,world);
        if(living&&(!item||living->time<item->time))item=living;
        if(m_world_session.settings().dimension=="overworld"){
            const auto resident=m_villages.trace_fishing_living(start,travel,item?item->time:cap,world);
            if(resident&&(!item||resident->time<item->time))item=resident;
        }
        return item;
    };
    const bool waiting=m_fishing_line->phase==Fishing_Line::Phase::Floating;
    const auto above_water=m_fishing_line->water_cell+glm::ivec3{0,1,0};
    // Use the resident raw sky channel, not combined brightness, time of
    // day, or a per-tick scan of the entire column. Artificial lights
    // and side-lit caves cannot turn covered water into open sky.
    const bool covered=waiting&&((world.get_packed_light_world(above_water.x,above_water.y,above_water.z)>>4u)<15u);
    const bool open_to_rain=waiting&&!covered&&
        (m_fishing_line->age+1)%4==0&&m_world_session.settings().dimension=="overworld"&&
        m_weather.get_weather()==Weather::Rain&&
        Precipitation_Climate::liquid_exposed(world,above_water);
    const auto event=m_fishing_line->tick(eye,sample,wait,open_to_rain,trace,covered);
    if(!event){m_fishing_line.reset();return;}
    if(std::getenv("OPTICRAFT_CMDFILE")){
        if(*event==Fishing_Line::Event::Landed)LOG_INFO("[Fishing] Float landed");
        if(*event==Fishing_Line::Event::Grounded)LOG_INFO("[Fishing] Hook grounded");
        if(*event==Fishing_Line::Event::Nibble)LOG_INFO("[Fishing] Bite");
        if(*event==Fishing_Line::Event::Item_Hooked)LOG_INFO("[Fishing] Hooked item");
        if(*event==Fishing_Line::Event::Living_Hooked)LOG_INFO("[Fishing] Hooked living");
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
    const auto& props=get_block_props(*type);
    return Row_Boats::Cell{*type,m_chunk_manager_ptr->get_block_meta_world(p.x,p.y,p.z),props.is_solid,props.shape==Block_Shape::None};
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
        return !f.each_support([&](glm::ivec3 wall){
            const auto cell=wall+Item_Frames::normals[f.side];
            const auto a=inspect_block_at(wall.x,wall.y,wall.z),b=inspect_block_at(cell.x,cell.y,cell.z);
            if(!a||!b)return true; // chunk absence must never drop owned items
            const auto& surface=get_block_props(*a);
            return surface.is_solid&&surface.shape==Block_Shape::None&&*b==Block_Types::Air;
        });
    },[&](const Item_Frames::Frame& f){
        try{
            std::function<void()> emit;
            if(!Entity_Recovery::prepare(*m_dropped_items_ptr,f.center(),f.drop(),std::span<const Item_Stack>(&f.item,1),game_rule(World_Game_Rules::Rule::Entity_Drops),emit))return false;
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
                    if(m_game_mode==Game_Mode::Survival&&!Entity_Recovery::prepare(*m_dropped_items_ptr,at,B::Wall_Art,{},game_rule(World_Game_Rules::Rule::Entity_Drops),emit))return true;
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
                    if(survival&&!Entity_Recovery::prepare(*m_dropped_items_ptr,at,B::Item_Frame,{},game_rule(World_Game_Rules::Rule::Entity_Drops),emit))return true;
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
        uint8_t art=0;
        glm::ivec3 anchor=wall;
        if(held==B::Wall_Art){
            const auto choice=m_item_frames.find_art(wall,*side,m_player_ptr->is_crouching(),[&](glm::ivec3 support){
                const auto exposed=support+Item_Frames::normals[*side];
                const auto a=inspect_block_at(support.x,support.y,support.z),b=inspect_block_at(exposed.x,exposed.y,exposed.z);
                return a&&b&&get_block_props(*a).is_solid&&get_block_props(*a).shape==Block_Shape::None&&*b==B::Air;
            });
            if(!choice)return true;
            anchor=choice->anchor;art=choice->art;
        }
        if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_item_frames.place(anchor,*side,art);})){
            m_audio.play(Audio::Sound::Cloth,glm::vec3(cell)+glm::vec3(.5f),.5f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(held==B::Wall_Art?"[Wall Art] Placed "+std::to_string(Item_Frames::art_width(art))+"x"+std::to_string(Item_Frames::art_height(art))+" at "+std::to_string(anchor.x)+" "+std::to_string(anchor.y)+" "+std::to_string(anchor.z)+" side "+std::to_string(unsigned(*side)):"[Frame] Placed");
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
                    if(!Entity_Recovery::prepare(*m_dropped_items_ptr,at,B::Armor_Display,stand.gear,game_rule(World_Game_Rules::Rule::Entity_Drops),publish))return true;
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

bool Game::boat_resident_fits(uint64_t id,glm::vec3 seat,float heading)const{
    const float scale=m_villages.boat_resident_scale(id);
    return scale>0.f&&Row_Boats::resident_clear(seat,heading,scale,[this](glm::ivec3 q){return boat_cell(q);});
}

bool Game::boat_animal_fits(uint64_t id,glm::vec3 seat,float heading)const{
    const auto shape=m_mobs.boat_animal(id);
    if(shape&&shape->humanoid)seat-=Row_Boats::heading_vector(heading)*.30f;
    return shape&&Row_Boats::body_clear(seat,{-shape->radius,0,-shape->radius},{shape->radius,shape->height,shape->radius},[this](glm::ivec3 q){return boat_cell(q);});
}
void Game::refresh_row_boat_residents(bool allow_boarding){
    const auto count=m_row_boats.boats().size();
    const bool overworld=m_world_session.settings().dimension=="overworld";
    for(size_t i=0;i<count;++i){
        const auto& b=m_row_boats.boats()[i];const auto id=b.resident;
        if(id&&(!overworld||!m_villages.seat_resident(id,Row_Boats::resident_seat(b),b.heading)))
            m_row_boats.release_resident(i,id);
        if(b.animal&&m_mobs.boat_animals_ready()){
            const auto shape=m_mobs.boat_animal(b.animal);
            if(!shape||!m_mobs.move_boat_animal(b.animal,shape->humanoid?Row_Boats::resident_seat(b):Row_Boats::animal_seat(b),b.heading))
                m_row_boats.release_animal(i,b.animal);
        }
    }
    if(!allow_boarding||!count||!m_chunk_manager_ptr||!m_player_ptr)return;
    // Empty hulls receive a bounded round-robin contact budget, not a chunk scan.
    const size_t budget=std::min<size_t>(count,8);
    const auto near=m_player_ptr->get_position();
    for(size_t j=0;j<budget;++j){
        const size_t i=(m_row_boat_scan+j)%count;const auto& b=m_row_boats.boats()[i];
        if(b.occupied()||b.pending_impact||glm::distance(b.position,near)>48.f)continue;
        const auto seat=Row_Boats::resident_seat(b);
        if(m_row_boats.player_rides(i)&&!boat_rider_fits(Row_Boats::player_seat(b.position,b.heading,1)))continue;
        const auto id=overworld?m_villages.boat_candidate(b.position,seat,*m_chunk_manager_ptr):0;
        if(id&&boat_resident_fits(id,seat,b.heading)){
            if(m_row_boats.board_resident(i,id)){
                if(m_villages.seat_resident(id,seat,b.heading)){
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Resident boarded id="+std::to_string(id));
                    continue;
                }
                m_row_boats.release_resident(i,id);
            }
        }
        auto animal_position=Row_Boats::animal_seat(b);
        const auto animal=m_mobs.boat_animal_candidate(b.position,animal_position,*m_chunk_manager_ptr);
        if(animal&&animal->humanoid)animal_position=Row_Boats::resident_seat(b);
        if(!animal||!Row_Boats::body_clear(animal_position,{-animal->radius,0,-animal->radius},{animal->radius,animal->height,animal->radius},
                [this](glm::ivec3 q){return boat_cell(q);}))continue;
        if(const auto token=m_row_boats.board_animal(i)){
            if(!m_mobs.board_boat_animal(animal->token,token,animal_position,b.heading)){m_row_boats.release_animal(i,token);continue;}
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Animal boarded id="+std::to_string(token));
        }
    }
    m_row_boat_scan=(m_row_boat_scan+budget)%count;
}

bool Game::release_row_boat_resident(size_t index){
    if(index>=m_row_boats.boats().size())return false;
    const auto& b=m_row_boats.boats()[index];const auto id=b.resident;
    const auto animal=b.animal;
    if(!id&&!animal)return true;
    if(id&&!m_villages.boat_resident(id))return m_row_boats.release_resident(index,id);
    if(animal&&!m_mobs.boat_animals_ready())return false;
    const auto shape=animal?m_mobs.boat_animal(animal):std::nullopt;
    if(animal&&!shape)return m_row_boats.release_animal(index,animal);
    const auto f=b.forward();const glm::vec3 right{-f.z,0,f.x};
    const auto read=[this](glm::ivec3 q){return boat_cell(q);};
    const float scale=id?m_villages.boat_resident_scale(id):1.f;
    const float radius=shape?shape->radius:.32f*scale;
    const float height=shape?shape->height:1.90f*scale;
    // Prefer solid shore before a swimmable exit. If the entire surrounding
    // space is obstructed or unknown the hull and passenger both stay intact.
    for(bool water:{false,true})for(float d:{1.15f,1.8f})for(auto direction:{right,-right,-f,f}){
        const auto p=b.position+d*direction;
        for(float offset:{0.f,1.f,-1.f}){
            auto feet=p;feet.y=std::floor(b.position.y)+offset+.02f;
            const auto below=read(glm::ivec3(glm::floor(feet-glm::vec3(0,.12f,0))));
            if(!below||(!water?(!below->solid||!below->full_top):below->type!=Block_Types::Water))continue;
            if(m_player_ptr&&glm::distance(feet,m_player_ptr->get_position())<.74f)continue;
            if(!Row_Boats::body_clear(feet,{-radius,0,-radius},{radius,height,radius},read))continue;
            if(id){
                if(!m_villages.release_boat_resident(id,feet)||!m_row_boats.release_resident(index,id))return false;
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Resident disembarked id="+std::to_string(id));
            }else{
                if(!m_mobs.release_boat_animal(animal,feet)||!m_row_boats.release_animal(index,animal))return false;
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Animal disembarked id="+std::to_string(animal));
            }
            return true;
        }
    }
    return false;
}

void Game::load_row_boats(){
    m_row_boat_scan=0;
    if(!m_row_boats.open(dimension_data_file("row_boats"))){
        m_mobs.disable_boat_animals();
        LOG_ERROR("Row boat file is invalid; its previous data was left unchanged.");
        return;
    }
    const auto path=dimension_data_file("boat_animals");
    std::error_code ec;const bool exists=std::filesystem::exists(path,ec);
    std::ifstream in;if(exists)in.open(path);
    if(ec||(exists&&!in)||!m_mobs.load_boat_animals(exists?&in:nullptr,[this](uint64_t id,glm::vec3 position){
        for(const auto& b:m_row_boats.boats())if(b.animal==id)
            return glm::distance(Row_Boats::animal_seat(b),position)<1.8f;
        if(m_row_boats.animal_token_allocated(id)&&m_rail_carts.available())
            for(const auto& c:m_rail_carts.carts())if(c.animal==id)
                return glm::distance(Rail_Carts::animal_seat(c),position)<1.8f;
        return false;
    })){
        m_mobs.disable_boat_animals();
        LOG_ERROR("Boat animal file is invalid; its previous data was left unchanged.");
    }
    refresh_row_boat_residents(false);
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
        if(m_row_boats.boats()[hit->index].pending_impact)return true;
        const auto p=m_row_boats.boats()[hit->index].position;
        if(right){
            const auto seat=Row_Boats::player_seat(m_row_boats.boats()[hit->index]);
            if(boat_rider_fits(seat)&&m_row_boats.board(hit->index)){
                m_fishing_line.reset();m_player_ptr->set_position(seat);m_player_ptr->set_riding(true);
                reset_player_interpolation();m_audio.play(Audio::Sound::Splash,p,.55f,2);
                push_chat_message("W/S: row   A/D: turn   Shift: disembark");
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Boarded");
            }
        }else if(left){
            if(m_row_boats.player_rides(hit->index))return true;
            std::function<void()> commit;
            try {
                if(m_game_mode==Game_Mode::Survival&&
                   !Entity_Recovery::prepare(*m_dropped_items_ptr,p,Block_Types::Row_Boat,{},game_rule(World_Game_Rules::Rule::Entity_Drops),commit))return true;
            }catch(const std::bad_alloc&){return true;}
            if(release_row_boat_resident(hit->index)&&m_row_boats.erase(hit->index)){
                if(commit)commit();
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Recovered");
            }
        }
        return true;
    }
    if(!right||held!=Block_Types::Row_Boat)return false;
    const auto read=[this](glm::ivec3 q){return boat_cell(q);};
    if(block.hit&&Row_Boats::ice_block(block.block_type)&&block.place_y==block.block_y+1){
        const glm::ivec3 q(block.block_x,block.block_y,block.block_z);
        try{
            if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_row_boats.spawn(q,look,read);})){
                m_audio.play(Audio::Sound::Ice,glm::vec3(q)+glm::vec3(.5f,1.f,.5f),.55f,2);
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Placed on ice");
            }
        }catch(const std::bad_alloc&){}
        return true;
    }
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
        return true; // A blocked water placement must not fall through to land.
    }
    // Hand placement on a dry, full, horizontal support. Dispensers continue
    // to call the water-only launch path and the existing hull test owns fit.
    if(block.hit&&block.place_x==block.block_x&&block.place_z==block.block_z&&block.place_y==block.block_y+1){
        const glm::ivec3 q(block.block_x,block.block_y,block.block_z);
        const auto support=read(q);
        if(support&&support->solid&&support->full_top){
            try{
                if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_row_boats.spawn(q,look,read);})){
                    m_audio.play(Audio::Sound::Wood,glm::vec3(q)+glm::vec3(.5f,1.f,.5f),.55f,2);
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Boat] Placed on land");
                }
            }catch(const std::bad_alloc&){}
        }
    }
    return true;
}

void Game::load_rail_carts(){
    m_rail_cart_scan=0;
    if(!m_rail_carts.open(dimension_data_file("rail_carts")))
        LOG_ERROR("Rail cart file is invalid; its previous data was left unchanged.");
}

bool Game::rail_animal_fits(uint64_t id,glm::vec3 seat,unsigned heading)const{
    if(!m_row_boats.animal_token_allocated(id)||!m_mobs.boat_animals_ready())return false;
    const auto shape=m_mobs.boat_animal(id);if(!shape||!shape->cart_pose_ready)return false;
    if(shape->humanoid)seat-=glm::vec3(Rail_Carts::directions[heading&3u])*.16f;
    return Row_Boats::body_clear(seat,{-shape->radius,0,-shape->radius},
        {shape->radius,shape->height,shape->radius},[this](glm::ivec3 q){return boat_cell(q);});
}

bool Game::release_rail_cart_resident(size_t index){
    if(index>=m_rail_carts.carts().size())return false;
    const auto& cart=m_rail_carts.carts()[index];const auto id=cart.resident,animal=cart.animal;
    if(!id&&!animal)return true;
    if(id&&!m_villages.boat_resident(id))return m_rail_carts.release_resident(index,id);
    if(animal&&!m_mobs.boat_animals_ready())return false;
    const auto shape=animal?m_mobs.boat_animal(animal):std::nullopt;
    if(animal&&!shape)return m_rail_carts.release_animal(index,animal);
    const auto center=cart.position(),f=glm::vec3(Rail_Carts::directions[cart.heading]);
    const glm::vec3 right{-f.z,0,f.x};
    const auto read=[this](glm::ivec3 q){return boat_cell(q);};
    const float scale=id?m_villages.boat_resident_scale(id):1.f;
    if(scale<=0.f)return false;
    const float radius=shape?shape->radius:.32f*scale,height=shape?shape->height:1.90f*scale;
    for(float d:{1.15f,1.8f})for(auto direction:{right,-right,-f,f})for(float dy:{0.f,1.f,-1.f}){
        auto feet=center+d*direction;feet.y=std::floor(center.y)+dy+.02f;
        const auto below=read(glm::ivec3(glm::floor(feet-glm::vec3(0,.12f,0))));
        if(!below||!below->solid||!below->full_top)continue;
        if(m_player_ptr&&glm::distance(feet,m_player_ptr->get_position())<.74f)continue;
        if(std::ranges::any_of(m_rail_carts.carts(),[&](const auto& other){
            return &other!=&cart&&glm::distance(feet,other.position())<.85f;
        }))continue;
        if(!Row_Boats::body_clear(feet,{-radius,0,-radius},{radius,height,radius},read))continue;
        if(id){
            if(!m_villages.release_boat_resident(id,feet)||!m_rail_carts.release_resident(index,id))return false;
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rail] Resident disembarked id="+std::to_string(id));
        }else{
            if(!m_mobs.release_boat_animal(animal,feet)||!m_rail_carts.release_animal(index,animal))return false;
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rail] Animal disembarked id="+std::to_string(animal));
        }
        return true;
    }
    return false;
}

void Game::refresh_rail_cart_residents(bool allow_boarding){
    if(!m_rail_carts.available()||!m_row_boats.available())return; // no competing unknown owner
    const auto count=m_rail_carts.carts().size();
    const bool overworld=m_world_session.settings().dimension=="overworld";
    for(size_t i=0;i<count;++i){
        const auto& c=m_rail_carts.carts()[i];const auto id=c.resident,animal=c.animal;
        if(!id&&!animal)continue;
        // Row boats are reconciled first after load. A damaged save never
        // binds the same stable resident or animal token to two vehicles.
        if(id){
            const bool boat_owns=std::ranges::any_of(m_row_boats.boats(),[&](const auto& b){return b.resident==id;});
            if(boat_owns||!overworld||!m_villages.seat_resident(id,Rail_Carts::resident_seat(c),Rail_Carts::resident_heading(c.heading))){
                m_rail_carts.release_resident(i,id);continue;
            }
        }else{
            if(!m_mobs.boat_animals_ready())continue;
            const auto shape=m_mobs.boat_animal(animal);
            if(m_row_boats.has_animal(animal)||!m_row_boats.animal_token_allocated(animal)||!shape){
                m_rail_carts.release_animal(i,animal);continue;
            }
            if(!m_mobs.move_boat_animal(animal,shape->humanoid?Rail_Carts::resident_seat(c):Rail_Carts::animal_seat(c),Rail_Carts::resident_heading(c.heading),true)){
                // The durable owner stays bound if a model cannot prepare its
                // pose. No movement or token loss until retry or safe release.
                m_rail_carts.stop_resident(i);continue;
            }
        }
        const auto bearing=c.bearing_cell();
        if(!c.derailed&&inspect_block_at(bearing.x,bearing.y,bearing.z)==Block_Types::Activator_Rail_On){
            if(release_rail_cart_resident(i)){
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(id?"[Rail] Resident ejected by activator":"[Rail] Animal ejected by activator");
            }else m_rail_carts.stop_resident(i);
        }
    }
    if(!allow_boarding||!count||!m_chunk_manager_ptr||!m_player_ptr)return;
    const size_t budget=std::min<size_t>(count,8);
    const auto near=m_player_ptr->get_position();
    for(size_t j=0;j<budget;++j){
        const auto i=(m_rail_cart_scan+j)%count;const auto& c=m_rail_carts.carts()[i];
        if(c.derailed||c.occupied()||c.cargo||c.engine||c.blast||m_rail_carts.player_rides(i)||glm::distance(c.position(),near)>48.f)continue;
        const auto bearing=c.bearing_cell();
        const auto block=inspect_block_at(bearing.x,bearing.y,bearing.z);
        if(!block||!Detector_Rail::track(*block)||*block==Block_Types::Activator_Rail_On)continue;
        const auto seat=Rail_Carts::resident_seat(c);const auto heading=Rail_Carts::resident_heading(c.heading);
        const auto id=overworld?m_villages.boat_candidate(c.position(),seat,*m_chunk_manager_ptr):0;
        if(id&&boat_resident_fits(id,seat,heading)&&m_rail_carts.board_resident(i,id)){
            if(m_villages.seat_resident(id,seat,heading)){
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rail] Resident boarded id="+std::to_string(id));
                continue;
            }else m_rail_carts.release_resident(i,id);
        }
        if(!m_mobs.boat_animals_ready())continue;
        auto animal_seat=Rail_Carts::animal_seat(c);
        const auto animal=m_mobs.boat_animal_candidate(c.position(),animal_seat,*m_chunk_manager_ptr);
        if(!animal)continue;
        if(animal->humanoid)animal_seat=seat;
        if(!Row_Boats::body_clear(animal_seat,{-animal->radius,0,-animal->radius},
            {animal->radius,animal->height,animal->radius},[this](glm::ivec3 q){return boat_cell(q);}))continue;
        const auto token=m_row_boats.allocate_animal_token();
        if(token&&m_rail_carts.board_animal(i,token)){
            if(m_mobs.board_boat_animal(animal->token,token,animal_seat,heading,true)){
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rail] Animal boarded id="+std::to_string(token));
            }else m_rail_carts.release_animal(i,token);
        }
    }
    m_rail_cart_scan=(m_rail_cart_scan+budget)%count;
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
    const bool blast=held==Rail_Carts::blast_item;
    if(m_rail_carts.carts().empty()&&held!=Block_Types::Rail_Cart&&!freight&&!engine&&!hopper&&!blast)return false;
    constexpr float reach=5.f;
    const auto block=Raycast::cast(eye,look,reach,*m_chunk_manager_ptr);
    const auto hit=m_rail_carts.aim(eye,look,block.hit?std::min(reach,block.distance+.02f):reach);
    if(hit){
        if(right){
            const auto& c=m_rail_carts.carts()[hit->index];
            if(c.blast){
                const auto cell=c.bearing_cell();
                const bool disposable=held==Fire_Charge::item;
                if(inspect_block_at(cell.x,cell.y,cell.z)&&(Portal_Ignition::is_ignition_item(held)||disposable)&&
                   (disposable?m_inventory_ptr->use_selected_after_commit(held,[&]{return m_rail_carts.arm_blast(hit->index);}):
                               m_rail_carts.arm_blast(hit->index))){
                    if(!disposable&&m_game_mode==Game_Mode::Survival)m_inventory_ptr->damage_selected_tool(1);
                    m_audio.play(Audio::Sound::Ignite,c.position(),.8f,3);
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Dynamite Cart] Armed by interaction");
                }
                return true; // not rideable
            }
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
            if(c.fuse_ticks)return true; // an active cart cannot be recovered
            if(c.cargo && c.cargo==m_freight_cargo)return true;
            std::function<void()> commit;
            try{
                if(c.cargo){
                    if(m_game_mode==Game_Mode::Survival){
                        if(!Entity_Recovery::prepare(*m_dropped_items_ptr,p,c.hopper?Rail_Carts::hopper_item:Rail_Carts::freight_item,c.cargo->slots,game_rule(World_Game_Rules::Rule::Entity_Drops),commit))return true;
                    }else if(std::any_of(c.cargo->slots.begin(),c.cargo->slots.end(),
                                         [](const auto& s){return !s.is_empty();})){
                        push_chat_message(tr("rail.freight_empty_first"));return true;
                    }
                }else if(m_game_mode==Game_Mode::Survival &&
                         !Entity_Recovery::prepare(*m_dropped_items_ptr,p,c.blast?Rail_Carts::blast_item:c.engine?Rail_Carts::engine_item:Block_Types::Rail_Cart,{},game_rule(World_Game_Rules::Rule::Entity_Drops),commit))return true;
            }catch(const std::bad_alloc&){return true;}
            if(release_rail_cart_resident(hit->index)&&m_rail_carts.erase(hit->index)){
                if(commit)commit();
                m_audio.play(Audio::Sound::Metal,p,.65f,2);
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Rail] Recovered");
            }
        }
        return true;
    }
    if(!right||(held!=Block_Types::Rail_Cart&&!freight&&!engine&&!hopper&&!blast))return false;
    if(!block.hit||!Detector_Rail::track(block.block_type))return false;
    const glm::ivec3 p(block.block_x,block.block_y,block.block_z);
    if(!Rail_Carts::track(p,[&](glm::ivec3 at){return inspect_block_at(at.x,at.y,at.z);},hopper,freight))return true;
    try{
        if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_rail_carts.spawn(p,Rail_Carts::heading_for(look),freight,engine,hopper,blast);})){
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
    if(hardcore_dead()||death_return_pending()){m_player_actions.interrupt_use();m_player_actions.reset_shield();m_block_interaction_ptr->cancel_actions();return;}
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
    if(usable&&pressed&&m_game_mode==Game_Mode::Creative&&!input.spectator&&
       (Mobs_Update::is_spawn_egg(held)||held==Fauna_Egg_Items::villager)){
        auto& world=*m_chunk_manager_ptr;
        const auto hit=Raycast::cast(eye,input.forward,6.f,world);
        if(hit.hit&&hit.block_type==B::Dungeon_Spawner){
            m_block_interaction_ptr->cancel_actions();m_player_actions.interrupt_use();
            if(Spawner_Rules::supports(held)&&m_player_ptr->is_alive()&&!m_mobs.is_riding()){
                const auto pos=glm::ivec3(hit.block_x,hit.block_y,hit.block_z);
                // Generated cages intentionally have no row; their authored encounter remains untouched.
                if(auto* e=world.get_block_entity(pos.x,pos.y,pos.z);e&&e->type==Block_Entity_Type::Mob_Spawner){
                    e->spawner_egg=held;e->spawner_ticks=Spawner_Rules::initial_ticks;
                    m_audio.play(Audio::Sound::Enchant,glm::vec3(pos)+glm::vec3(.5f),.65f,2);
                    push_chat_message(tr("spawner.configured"));
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Mob Spawner] Configured "+std::to_string(unsigned(held)));
                }else push_chat_message(tr("spawner.authored"));
            }else push_chat_message(tr("spawner.unsupported"));
            return true;
        }
    }
    if(usable&&pressed&&held==Fauna_Egg_Items::villager){
        m_block_interaction_ptr->cancel_actions();m_player_actions.interrupt_use();
        if(input.spectator||!m_player_ptr->is_alive()||m_mobs.is_riding()||
           m_world_session.settings().dimension!="overworld")return true;
        auto& world=*m_chunk_manager_ptr;
        const auto hit=Raycast::cast(eye,input.forward,6.f,world);
        const auto feet=hit.hit?glm::vec3(float(hit.place_x)+.5f,float(hit.place_y),float(hit.place_z)+.5f):eye+input.forward*3.f;
        if(m_inventory_ptr->use_selected_after_commit(held,[&]{return m_villages.spawn_egg_resident(feet,world);})){
            m_audio.play(Audio::Sound::Enchant,feet,.65f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Villager egg] Player spawn");}catch(...){}
        }
        return true;
    }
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
    const auto tone=F::tone_for(hand.type);
    if(!tone)return false;
    if(m_mobs.is_riding()||m_player_ptr->is_gliding())return true;
    m_block_interaction_ptr->cancel_actions();
    m_player_actions.interrupt_use();
    const auto origin=input.eye+glm::vec3(0,.20f,0);
    const auto& chunks=std::as_const(*m_chunk_manager_ptr);
    auto outcome=F::Result::Aborted;
    try{
        outcome=m_festival_lights.launch(*tone,origin,input.tick,[&](glm::vec3 start){
            return F::clear_column(start,Config::world_min_y,Config::world_max_y,[&](int x,int y,int z){
                const auto c=chunks.get_chunk_coords_for_world(x,y,z);
                return chunks.is_chunk_loaded(c.x,c.y,c.z)&&chunks.get_loaded_block_world(x,y,z)==B::Air;
            });
        },[&]{
            return m_inventory_ptr->use_selected_after_commit(hand.type,[]() noexcept {return true;});
        });
        if(outcome==F::Result::Launched){
            m_audio.play(Audio::Sound::Cloth,origin,.36f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(std::string("[Festival] Launch ")+F::tone_name(*tone));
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
    if(usable&&pressed&&!m_mobs.is_riding()&&
       (m_mobs.has_held_leads()||held==Block_Types::Air||held==Animal_Lead::item)){
        const auto hit=Raycast::cast(eye,input.forward,5.f,*m_chunk_manager_ptr);
        if(hit.hit&&(entity_distance<0.f||hit.distance<=entity_distance)&&get_block_props(hit.block_type).shape==Block_Shape::Fence&&
           inspect_block_at(hit.block_x,hit.block_y,hit.block_z)==hit.block_type){
            const glm::ivec3 post{hit.block_x,hit.block_y,hit.block_z};
            const bool has_held=m_mobs.has_held_leads();
            const bool tied=has_held&&m_mobs.use_lead_post(post);
            const unsigned released=!has_held&&m_dropped_items_ptr?
                m_mobs.release_lead_post(post,*m_dropped_items_ptr):0;
            if(tied||released){
                m_block_interaction_ptr->cancel_actions();
                m_audio.play(Audio::Sound::Cloth,glm::vec3(post)+glm::vec3(.5f),.6f,2);
                if(std::getenv("OPTICRAFT_CMDFILE"))try{
                    if(tied)LOG_INFO("[Lead] Tied to fence");
                    else LOG_INFO("[Lead] Untied from fence count="+std::to_string(released));
                }catch(...){}
                return true;
            }
        }
    }
    if(usable&&pressed&&input.survival&&Banner_Wash::patterned(held)){
        const auto hit=Raycast::cast(eye,input.forward,5.f,*m_chunk_manager_ptr);
        if(hit.hit&&hit.block_type==Cauldron_Logic::block&&(entity_distance<0.f||hit.distance<=entity_distance)&&
           inspect_block_at(hit.block_x,hit.block_y,hit.block_z)==Cauldron_Logic::block){
            const glm::ivec3 p{hit.block_x,hit.block_y,hit.block_z};
            auto& chunks=*m_chunk_manager_ptr;
            const auto level=chunks.get_block_meta_world(p.x,p.y,p.z);
            if(Banner_Wash::commit(*m_inventory_ptr,size_t(m_inventory_ptr->get_selected_grid_index()),level,[&](uint8_t next) noexcept{
                try{return chunks.set_plant_block_world(p,Cauldron_Logic::block,next);}
                catch(...){return false;}
            })){
                m_audio.play(Audio::Sound::Splash,glm::vec3(p)+glm::vec3(.5f),.53f,2);
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Cauldron] Washed banner level="+std::to_string(level-1));
            }
            m_block_interaction_ptr->cancel_actions();return true;
        }
    }
    if(usable&&pressed&&input.survival&&leather_armor(held)){
        auto* selected=m_inventory_ptr->get_panel_slot_mutable(size_t(m_inventory_ptr->get_selected_grid_index()));
        if(selected&&selected->type==held&&selected->leather_color){
            const auto hit=Raycast::cast(eye,input.forward,5.f,*m_chunk_manager_ptr);
            if(hit.hit&&hit.block_type==Cauldron_Logic::block&&(entity_distance<0.f||hit.distance<=entity_distance)&&
               inspect_block_at(hit.block_x,hit.block_y,hit.block_z)==Cauldron_Logic::block){
                const glm::ivec3 p{hit.block_x,hit.block_y,hit.block_z};
                auto& chunks=*m_chunk_manager_ptr;
                const auto level=chunks.get_block_meta_world(p.x,p.y,p.z);
                if(Leather_Wash::commit(*selected,level,[&](uint8_t next) noexcept {
                    try{return chunks.set_plant_block_world(p,Cauldron_Logic::block,next);}
                    catch(...){return false;}
                })){
                    m_audio.play(Audio::Sound::Splash,glm::vec3(p)+glm::vec3(.5f),.53f,2);
                    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Cauldron] Washed armor level="+std::to_string(level-1));
                }
                m_block_interaction_ptr->cancel_actions();return true;
            }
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
            m_mobs.splash_potion(vent->origin,Coffer_Gas::radius,pulse,visible,m_dropped_items_ptr.get(),Coffer_Gas::damage,game_rule(World_Game_Rules::Rule::Mob_Loot));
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
        }else if(m_world_session.settings().dimension=="nether"||m_world_session.settings().dimension=="end"){
            const auto anchor=Bed_Respawn::from_half(*bed,meta);
            const auto center=Bed_Respawn::head_at(anchor);
            // Existing virtual blast transaction consumes the two source
            // halves together, with no bed drop and no respawn/time change.
            if(!detonate(center,5.f,18.f,Blast_Source::Bed)){
                deny("unavailable","bed.spawn_unavailable");return false;
            }
            push_chat_message(tr("bed.unstable"));
            if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Bed Respawn] Unsafe dimension bed exploded");}catch(...){}
            return false;
        }else if(m_world_session.settings().dimension!="overworld"||m_day_night_cycle.is_frozen()){
            deny("dimension","bed.overworld_only");
        }else if(m_day_night_cycle.get_normalized_time()<0.50f&&!m_weather.thundering()){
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
            const bool skip_night=game_rule(World_Game_Rules::Rule::Daylight);
            if(skip_night){m_day_night_cycle.set_day_count(m_day_night_cycle.get_day_count()+1);
                m_day_night_cycle.set_normalized_time(0.02f);}
            m_world_session.settings().day_count=m_day_night_cycle.get_day_count();
            m_world_session.settings().day_time=m_day_night_cycle.get_normalized_time();
            // Only a committed, safe sleep clears precipitation and any
            // in-progress lightning. A rejected bed never alters the storm.
            if(game_rule(World_Game_Rules::Rule::Weather)&&(m_weather.get_weather()!=Weather::Clear||m_weather.thundering())){
                set_weather(Weather::Clear);
                if(std::getenv("OPTICRAFT_CMDFILE")&&m_weather.get_weather()==Weather::Clear&&!m_weather.thundering())
                    try{LOG_INFO("[Bed Respawn] Weather cleared after sleep");}catch(...){}
            }
            m_audio.play(Audio::Sound::Click,glm::vec3(*bed)+glm::vec3(.5f),.65f,2);
            if(skip_night)push_chat_message(tr("bed.good_morning"));
            if(changed)push_chat_message(tr("bed.spawn_set"));
            if(personal)award_advancement(Advancements::Id::Sleep);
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
        if (Portal_Ignition::is_ignition_item(portal_item)||portal_item==Fire_Charge::item) {
            const Raycast_Hit hit = Raycast::cast(eye, input.forward, 6.0f,
                                                 *m_chunk_manager_ptr);
            bool portal_lit=false;
            const auto ignite=[&]{
                portal_lit = hit.hit && hit.block_type == Block_Types::Obsidian &&
                    ignite_targeted_nether_portal({hit.block_x,hit.block_y,hit.block_z},
                                                 {hit.place_x,hit.place_y,hit.place_z});
                if(portal_lit)return true;
                if (hit.hit && hit.block_type == Block_Types::Dynamite)
                    return m_tnt.arm({hit.block_x,hit.block_y,hit.block_z},m_tick.current_tick(),20);
                return hit.hit && hit.block_type != Block_Types::Fire &&
                    m_fire.ignite(glm::ivec3(hit.place_x,hit.place_y,hit.place_z),*m_chunk_manager_ptr);
            };
            const bool disposable=portal_item==Fire_Charge::item;
            const bool lit=disposable?m_inventory_ptr->use_selected_after_commit(portal_item,ignite):ignite();
            if(lit&&!disposable&&m_game_mode==Game_Mode::Survival)m_inventory_ptr->damage_selected_tool(1);
            if(lit){
                m_audio.play(portal_lit?Audio::Sound::Portal:Audio::Sound::Ignite,glm::vec3(hit.place_x,hit.place_y,hit.place_z)+glm::vec3(.5f),.8f,3);
                if(disposable&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Fire Charge] Ignited");
            }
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
    mob_input.right_click = input.right_pressed && !holding_projectile && !holding_egg && !Portal_Ignition::is_ignition_item(portal_item) && portal_item!=Fire_Charge::item && portal_item!=Block_Types::Eye_Of_Ender;
    mob_input.left_click = input.left_pressed && m_player_actions.attack_available(input.tick);
    mob_input.sword_sweep_ready = mob_input.left_click && m_player_ptr->is_on_ground() &&
        !m_player_ptr->is_flying() && !m_player_ptr->is_gliding() && !m_player_ptr->is_in_liquid() &&
        !m_input_ptr->get_tick_movement_input().sprint && !m_mobs.is_riding() && !m_portal_transit.landing();
    const auto movement=m_input_ptr->get_tick_movement_input();
    mob_input.sprint_hit_ready=mob_input.left_click&&Sprint_Hit::ready(movement.sprint,movement.forward>0.f,
        !input.spectator&&!movement.crouch&&!m_player_ptr->is_crouching()&&!m_player_ptr->is_flying()&&
        !m_player_ptr->is_gliding()&&!m_player_ptr->is_in_liquid()&&!m_mobs.is_riding()&&!m_portal_transit.landing(),
        m_player_ptr->get_food_level(),m_player_ptr->get_horizontal_speed());
    mob_input.survival = m_game_mode == Game_Mode::Survival;
    mob_input.critical_hit_ready=mob_input.left_click&&Critical_Hit::eligible(
        m_player_ptr->falling_for_critical_hit(),movement.sprint&&movement.forward>0.f&&m_player_ptr->get_food_level()>6,
        mob_input.survival,mob_input.block_targets_entity&&!input.spectator&&!m_portal_transit.landing(),m_player_ptr->is_alive());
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
        m_player_actions.start_attack(input.tick,seconds/Mining_Work::haste_attack(m_player_ptr->effects().amplifier(Status_Effect::Haste)));
    }
    bool landed_halo_punch=false;
    if(village_target && mob_input.block_targets_entity) {
        std::string feedback;
        if(mob_input.right_click&&!input.spectator&&m_player_ptr->is_alive()&&
           mob_input.held_block==Block_Types::Iron_Ingot){
            using R=Village_System::Iron_Repair_Result;
            const auto repair=m_villages.repair_iron_golem(*m_inventory_ptr);
            if(repair!=R::No_Target){
                m_block_interaction_ptr->cancel_actions();
                if(repair==R::Repaired)m_audio.play(Audio::Sound::Metal,eye+input.forward*entity_distance,.8f,3);
                return;
            }
        }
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
            &m_player_ptr->effects(),mob_input.melee_ignition,false,m_chunk_manager_ptr.get(),true,mob_input.critical_hit_ready);
        if (!was_trading && m_villages.trade_open()) {m_inventory_ptr->return_craft_to_inventory();m_ui_actions.reset_session();}
        if(used) {
            m_block_interaction_ptr->cancel_actions();
            if(!feedback.empty())push_chat_message(feedback);
        }
        landed_halo_punch=halo_punch&&used;
        if(!used&&mob_input.right_click&&!mob_input.left_click&&entity_distance>=0.f&&
           !input.spectator&&m_player_ptr->is_alive()&&!m_mobs.is_riding()&&
           Fishing_Line::can_use_offhand(mob_input.held_block,get_block_props(mob_input.held_block).tool_type,
                                        m_inventory_ptr->offhand().type)){
            m_block_interaction_ptr->cancel_actions();
            use_fishing_rod(eye,Fishing_Line::offhand_slot);
        }
    } else {
        const auto result=m_mobs.interact(mob_input,*m_dropped_items_ptr);
        // Этот флаг ставится только после попадания обычной атакой в Survival.
        landed_halo_punch=halo_punch&&result.damage_held_tool;
        apply_mob_result(result);
        // A selected actor may decline the main-hand interaction (a rabbit
        // with an empty hand, for example). Only then may the offhand rod
        // consume the click. A pet command, feeding, mounting or another
        // successful actor action keeps priority.
        if(mob_input.right_click&&!mob_input.left_click&&mob_input.block_targets_entity&&entity_distance>=0.f&&
           !result.cancel_block_actions&&!input.spectator&&m_player_ptr->is_alive()&&!m_mobs.is_riding()&&
           Fishing_Line::can_use_offhand(mob_input.held_block,get_block_props(mob_input.held_block).tool_type,
                                        m_inventory_ptr->offhand().type)){
            m_block_interaction_ptr->cancel_actions();
            use_fishing_rod(eye,Fishing_Line::offhand_slot);
        }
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
            if(!m_spectator&&shared_chest_entity(entity->type)&&
               (m_mobs.cat_blocks_chest(selection.anchor)||(selection.peer&&m_mobs.cat_blocks_chest(*selection.peer)))){
                push_chat_message(tr("container.cat_blocked"));
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Chest] Blocked by sitting cat");
                return;
            }
            m_container_session.open(*entity);
            m_world_container.bind(selection);
            m_beacon_draft.reset();
            if(entity->type==Block_Entity_Type::Expedition_Beacon){
                const int tier=m_chunk_manager_ptr->expedition_beacon_level(pos);
                const auto meta=m_chunk_manager_ptr->get_block_meta_world(pos.x,pos.y,pos.z);
                m_beacon_draft=Beacon_Draft{Beacon_Logic::focus(meta,tier),Beacon_Logic::secondary(meta,tier)};
                const auto held=m_inventory_ptr->get_selected_block();
                if(Beacon_Logic::payment(held)){
                    m_beacon_draft->payment=Inventory::k_panel_hotbar_start+m_inventory_ptr->get_selected_index();
                    m_beacon_draft->expected=held;
                }
                if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Beacon] Selection opened");
            }
            if(shared_chest_entity(entity->type)&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Chest] Opened inventory");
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
        if(type==Block_Types::Cake||type==Snow_Layers::block){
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
    if(is_hardcore())return std::string(Hardcore_Rules::debug_name(hardcore_tier()))+(hardcore_dead()?" SPECTATOR":"");
    if (m_spectator) return "SPECTATOR";
    return m_game_mode == Game_Mode::Survival ? "SURVIVAL" : "CREATIVE";
}

void Game::apply_game_mode(Game_Mode mode, bool spectator) {
    if(death_return_pending()||!Hardcore_Rules::permits_mode(hardcore_state(),mode==Game_Mode::Survival,spectator))return;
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
    m_mobs.set_peaceful_mode(Difficulty_Rules::is_peaceful(get_difficulty()));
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
    if(m_world_session.settings().dimension=="overworld")m_world_session.settings().death_return_pending=false;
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

bool Game::tick_death_return() {
    if(!death_return_pending())return false;
    if(m_world_session.settings().dimension=="overworld"){
        begin_bed_or_spawn_respawn(false);return true;
    }
    if(!m_world_session.transition().pending()){
        if(m_death_return_retry_ticks>0)--m_death_return_retry_ticks;
        else {
            m_death_return_retry_ticks=100; // bounded retry on rejected/rolled-back attach
            (void)switch_dimension("overworld",false);
        }
    }
    return true;
}

void Game::start_player_respawn(bool explicit_command) {
    if(death_return_pending())return;
    // Both real death and the existing explicit death commit here once,
    // before a bed probe, any special chest close, or Stone Oath release.
    const bool committed=m_game_mode==Game_Mode::Survival&&!m_spectator&&m_inventory_ptr&&
       (explicit_command||!m_player_ptr->is_alive());
    const bool fatal_hardcore=committed&&is_hardcore()&&!hardcore_dead();
    if(fatal_hardcore){
        if(explicit_command)m_player_ptr->mark_explicit_death();
        // Commit the monotonic death file under the world session lock
        // before any irreversible death/drop transition. On IO failure the
        // player remains dead and the next authoritative tick can retry.
        if(!Hardcore_Death::commit(m_world_session.checkpoint().root_path(),m_world_session.settings().seed)){
            if(!m_hardcore_marker_warning){
                LOG_ERROR("Hardcore death marker could not be committed");
                try{push_chat_message(tr("hardcore.save_error"));}catch(...){}
                m_hardcore_marker_warning=true;
            }
            return;
        }
        m_hardcore_marker_warning=false;
        m_hardcore.store(Hardcore_Rules::State::Dead,std::memory_order_relaxed);
        m_world_session.settings().hardcore=Hardcore_Rules::State::Dead;
    }
    if(committed){
        m_player_actions.clear_shield();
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
    if(committed&&m_dropped_items_ptr&&!game_rule(World_Game_Rules::Rule::Keep_Inventory)){
        const auto result=m_inventory_ptr->drop_all_after_death(m_container_session.death_cursor(),{
            this,[](void* owner,std::span<const Item_Stack> stacks,int xp,std::function<void()>& commit){
                auto& game=*static_cast<Game*>(owner);
                return game.m_dropped_items_ptr->prepare_mob_rewards(game.m_player_ptr->get_position(),stacks,xp,commit);
            }});
        if(!result.retained){
            m_inventory_drag_origin=-1;m_ui_actions.reset_session();close_container();
        }else try{push_chat_message(tr("death.items_retained"));}catch(const std::bad_alloc&){}
        if(std::getenv("OPTICRAFT_CMDFILE"))try{
            LOG_INFO("[Death inventory] stacks="+std::to_string(result.stacks)+" xp="+std::to_string(result.xp)+
                     " retained="+std::to_string(result.retained));
        }catch(const std::bad_alloc&){}
    }else if(committed&&m_dropped_items_ptr){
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
    if(fatal_hardcore){
        if(inventory_panel_open())on_inventory_closed();
        close_crypt_menu();
        m_ui_actions.reset_session();m_gameplay_inputs.reset();
        if(m_mobs.is_riding())apply_mob_result(m_mobs.dismount(false,mob_view(),Mob_Blocked_Fn{}));
        if(is_container_open()){
            if(m_container_session.get_type()==Block_Entity_Type::Signal_Chest)
                m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),std::nullopt);
            close_container();
        }
        // Keep this world, but the survival actor is never recreated.
        // Existing spectator movement needs a valid camera/body position.
        finish_player_respawn(m_spawn_position,"hardcore",explicit_command);
        apply_game_mode(Game_Mode::Creative,true);
        settings.game_mode="spectator";settings.difficulty=Hardcore_Rules::base_difficulty(hardcore_tier());
        try{push_chat_message(tr("hardcore.death"));}catch(...){}
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Hardcore] permanent spectator");
        return;
    }
    if(committed&&(settings.dimension=="nether"||settings.dimension=="end")){
        if(m_mobs.is_riding())apply_mob_result(m_mobs.dismount(false,mob_view(),Mob_Blocked_Fn{}));
        if(inventory_panel_open())on_inventory_closed();
        if(is_container_open()){
            if(m_container_session.get_type()==Block_Entity_Type::Signal_Chest)
                m_logic.open_signal_chest(make_chunk_world(*m_chunk_manager_ptr),std::nullopt);
            close_container();
        }
        close_crypt_menu();m_ui_actions.reset_session();m_gameplay_inputs.reset();
        m_player_ptr->mark_explicit_death();m_player_ptr->clear_consumable_effects();
        m_player_ptr->reset_velocity();m_fishing_line.reset();
        m_block_interaction_ptr->cancel_actions();
        // Inventory and physical drops still belong to this dimension. The source
        // checkpoint owns a one-way pending return; reopen never repeats death.
        settings.death_return_pending=true;
        m_death_return_retry_ticks=0;
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Realm Respawn] source death committed");
        (void)tick_death_return();return;
    }
    begin_bed_or_spawn_respawn(explicit_command);
}

void Game::begin_bed_or_spawn_respawn(bool explicit_command) {
    auto& settings=m_world_session.settings();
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
    if(hardcore_dead()||m_pending_bed_respawn||death_return_pending())return;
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
    if(ok&&m_crops_ptr)try{if(type==Block_Types::Reed)m_crops_ptr->register_reed(position);else if(type==Block_Types::Cactus)m_crops_ptr->register_cactus(position);}catch(const std::bad_alloc&){}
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
