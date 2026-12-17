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
#include "world/blocks/Record_Player.h"
#include "world/fluids/Liquid_Bucket.h"
#include "world/logic/Cauldron_Logic.h"
#include "world/logic/Copper_Gates.h"
#include "world/logic/Echo_Sensor.h"
#include "world/logic/Hopper.h"
#include "world/portals/Portal_Ignition.h"
#include <algorithm>
#include <cctype>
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
    sync_thorn_crown();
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

    const bool echo_move=!m_player_ptr->wears_moon_mantle()&&m_logic.has_echo_sensors()&&!m_portal_transit.landing()&&!m_spectator&&!m_mobs.is_riding();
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
        m_minimap.bind(dimension_data_file("waypoints"),m_world_session.settings().seed);
        m_minimap.add_waypoint(m_player_ptr->get_position(),true);
        m_fishing_line.reset();
        m_player_actions.reset_shield();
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
    if(m_spectator||!m_player_ptr->is_alive()||m_world_session.transition().pending()||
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
    if(!m_item_frames.available()||m_mobs.is_riding()||m_world_session.transition().pending())return false;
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
    using B=Block_Types;
    if(m_world_session.settings().dimension!="overworld")return {};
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
        :LB::pour(item,*type,meta,m_world_session.settings().dimension=="nether");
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
    if (try_priority_world_action(input, held)) return;
    if (m_player_actions.step_shield(input, held, inventory, blocks)) return;
    if (try_flask_or_rod(input, held)) return;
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
    if(usable&&pressed&&(held==k_blank_survey_map||held==k_filled_survey_map)&&use_survey_map())return true;
    if(usable && pressed && use_sign(eye,input.forward))return true;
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

bool Game::try_world_tool(const Player_Actions::Input& input,const Player_Actions::Held& hand,float entity_distance) {
    const auto held = hand.type;
    const auto eye = input.eye;
    const bool usable = hand.usable, pressed = input.right_pressed;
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
        (offhand_fishing||equip_crown)?&unused_secondary_click:nullptr
    ); }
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
        const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(bed->x,bed->y,bed->z);
        if(!m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z))return false;
        const auto type=m_chunk_manager_ptr->get_block_world(bed->x,bed->y,bed->z);
        const auto meta=m_chunk_manager_ptr->get_block_meta_world(bed->x,bed->y,bed->z);
        const auto other=Bed_Mechanics::companion(*bed,meta);
        const auto oc=m_chunk_manager_ptr->get_chunk_coords_for_world(other.x,other.y,other.z);
        if(!Bed_Mechanics::is_bed(type)||!m_chunk_manager_ptr->is_chunk_loaded(oc.x,oc.y,oc.z)||
           m_chunk_manager_ptr->get_block_world(other.x,other.y,other.z)!=type||
           !Bed_Mechanics::paired(meta,m_chunk_manager_ptr->get_block_meta_world(other.x,other.y,other.z))){
            push_chat_message(tr("bed.incomplete"));
        }else if(m_world_session.settings().dimension!="overworld" || m_day_night_cycle.is_frozen()){
            push_chat_message(tr("bed.overworld_only"));
        }else if(m_day_night_cycle.get_normalized_time()<0.50f){
            push_chat_message(tr("bed.night_only"));
        }else{
            // One atomic game-tick transition: advances the lunar/solar phases
            // and skips the remaining night without simulating hours of world ticks.
            m_day_night_cycle.set_day_count(m_day_night_cycle.get_day_count()+1);
            m_day_night_cycle.set_normalized_time(0.02f);
            m_world_session.settings().day_count=m_day_night_cycle.get_day_count();
            m_world_session.settings().day_time=m_day_night_cycle.get_normalized_time();
            m_audio.play(Audio::Sound::Click,glm::vec3(*bed)+glm::vec3(.5f),.65f,2);
            push_chat_message(tr("bed.good_morning"));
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
            if (hit.hit && hit.block_type == Block_Types::End_Portal_Frame &&
                m_inventory_ptr->use_selected_after_commit(portal_item,[&]{
                    return insert_ender_eye(glm::ivec3(hit.block_x, hit.block_y, hit.block_z));
                })) {
                m_audio.play(Audio::Sound::Portal,glm::vec3(hit.block_x,hit.block_y,hit.block_z),.7f,3);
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
    mob_input.survival = m_game_mode == Game_Mode::Survival;
    mob_input.held_block = m_inventory_ptr->get_selected_block();
    mob_input.held_stack = mob_input.held_block==Block_Types::Mob_Name_Tag
        ? m_inventory_ptr->get_hotbar_slot(static_cast<size_t>(m_inventory_ptr->get_selected_index()))
        : m_inventory_ptr->get_selected_stack();
    mob_input.inventory = m_inventory_ptr.get();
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
        const bool was_trading = m_villages.trade_open();
        const bool used=m_villages.interact(mob_input.right_click,mob_input.left_click,
            mob_input.player.position,mob_input.held_stack,mob_input.survival,feedback);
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
                            m_ambience.stop_record_at(m_audio, pos);
                        }else{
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
    if(m_rail_carts.ridden())dismount_rail_cart(true);
    if(m_row_boats.ridden())dismount_row_boat(false);
    m_player_actions.reset_shield();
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
void Game::teleport_player(const glm::vec3& pos) {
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

void Game::kill_player() {
    if(m_rail_carts.ridden())dismount_rail_cart(false);
    if(m_row_boats.ridden())dismount_row_boat(false);
    m_expedition.break_continuity();
    reset_audio_world();
    m_minimap.bind(dimension_data_file("waypoints"),m_world_session.settings().seed);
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
