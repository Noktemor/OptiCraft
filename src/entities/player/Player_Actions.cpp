#include "world/blocks/Shield_Banner_Rules.h"
#include "entities/items/Experience_Flask.h"
#include "entities/player/Player_Actions.h"

#include "audio/WorldAudio.h"
#include "core/game/Tick.h"
#include "core/game/World_Audio_Cues.h"
#include "entities/effects/Status_Effects.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "entities/player/Milk_Use.h"
#include "entities/player/Player.h"
#include "mobs/Mobs_Update.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Effects.h"
#include "utils/configs/Config_World.h"
#include "utils/logging/Logger.h"
#include "world/blocks/Block_Interaction.h"
#include "world/enchanting/Bow_Force.h"
#include "world/chunks/Chunk_Manager.h"

#include <algorithm>
#include <cstdlib>

namespace {
using B = Block_Types;
constexpr float potion_drink_seconds = .8f;
float drink_duration(Block_Types type) {
    return type == B::Milk_Bucket ? Milk_Use::seconds : potion_drink_seconds;
}
}

void Player_Actions::drop(const Input& input, Actor actor) {
    const auto eye = input.eye;
    if(unsigned drop=input.drop_request;drop && !input.spectator && actor.player.is_alive()) {
        auto* selected=actor.inventory.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+size_t(actor.inventory.get_selected_index()));
        if(selected&&!selected->is_empty()) {
            bool published=false;
            try {
                auto stack=*selected;
                if(drop!=2)stack.count=1;
                const auto front=input.forward;
                actor.drops.spawn(stack,eye,front*5.f+glm::vec3(0,1.f,0),1.5f);
                selected->count-=stack.count;
                if(selected->count<=0)*selected={};
                published=true;
            } catch(const std::bad_alloc&) { /* no inventory mutation before successful publication */ }
            if(published)actor.audio.play(Audio::Sound::Drop,{},.6f,2,true);
        }
    }
}

Player_Actions::Held Player_Actions::read_held(const Input& input, const Player& player,
                                              const Inventory& inventory) {
    const auto held = inventory.get_selected_block();
    const bool milk = held == B::Milk_Bucket;
    return {held, inventory.get_selected_index(), player.is_alive() && !input.spectator, milk,
            milk || is_drinkable(held),
            is_potion(held) || held == Water_Splash::item || held == B::Bow || held == B::Snowball || held == B::Egg || held == Experience_Flask::item || held == B::Rift_Crystal};
}

bool Player_Actions::step_shield(const Input& input, const Held& hand, const Inventory& inventory,
                                 Block_Interaction& blocks) {
    const auto [held, slot, usable, drinking_milk, drinking, holding_projectile] = hand;
    const bool down = input.right_held;
    auto shield_hand=Shield_Guard::Hand::None;
    if(usable&&down){
        const auto& item=get_block_props(held);
        if(Shield_Banner::shield(held))shield_hand=Shield_Guard::Hand::Main;
        else if(Shield_Banner::shield(inventory.offhand().type)&&
                (held==B::Air||(item.tool_type!=Tool_Type::None&&item.impulse_speed<=0.f&&item.impulse_speed_water<=0.f))&&
                !holding_projectile&&!drinking)
            shield_hand=Shield_Guard::Hand::Off;
    }
    m_shield_guard.update(shield_hand,slot);
    if(shield_hand!=Shield_Guard::Hand::None){
        blocks.cancel_actions();
        interrupt_use();
        return true;
    }
    return false;
}

bool Player_Actions::step_held_item(const Input& input, const Held& hand, Actor actor,
                                    Block_Interaction& blocks, bool riding_mob,
                                    const std::function<bool(Block_Types, glm::vec3)>& drink_potion) {
    const auto [held, slot, usable, drinking_milk, drinking, holding_projectile] = hand;
    const auto eye = input.eye;
    const float delta_time = input.seconds;
    const bool pressed = input.right_pressed;
    const bool down = input.right_held;
    if(!usable||slot!=m_use_slot||held!=m_use_item){interrupt_use();}
    if(usable&&pressed&&(held==B::Bow||drinking)){m_use_slot=slot;m_use_item=held;}
    bool release_bow=false;float bow_power=0.f;
    if(held==B::Bow&&m_use_item==held){
        if(down)m_bow_charge=std::min(1.f,m_bow_charge+delta_time);
        else {bow_power=m_bow_charge;release_bow=bow_power>=.15f;m_bow_charge=0;m_use_item=B::Air;m_use_slot=-1;}
    }
    if(drinking&&m_use_item==held){
        if(!down){m_drink_progress=0;m_use_item=B::Air;m_use_slot=-1;}
        else if((m_drink_progress+=delta_time)>=drink_duration(held)){
            m_drink_progress=0;m_use_item=B::Air;m_use_slot=-1;
            try {
                const bool committed=drinking_milk
                    ? Milk_Use::drink_bucket(actor.inventory,input.survival,
                        [&actor]() noexcept {actor.player.clear_consumable_effects();})
                    : drink_potion(held,eye);
                if(committed){
                    actor.audio.play(Audio::Sound::Swallow,{},.8f,2,true);
                    if(std::getenv("OPTICRAFT_CMDFILE"))
                        LOG_INFO(drinking_milk?"[Milk] Drank milk":"[Brewing] Drank "+get_block_props(held).name);
                }
            }catch(const std::bad_alloc&){}
        }
    }
    if(holding_projectile&&usable&&(held==B::Bow?release_bow:(!is_drinkable(held)&&pressed))){
        blocks.cancel_actions();
        if(input.tick<m_next_projectile_tick||(held==B::Rift_Crystal&&riding_mob))return true;
        const bool survival=input.survival;
        const float speed=held==B::Bow?30.f*bow_power:(held==B::Snowball||held==B::Egg)?18.f:held==B::Rift_Crystal?20.f:Config::potion_throw_speed;
        const auto front=input.forward;
        const int draw_level=held==B::Bow&&survival?actor.inventory.selected_bow_force():0;
        const float arrow_damage=held==B::Bow?Bow_Force::arrow_damage(bow_power,draw_level):0.f;
        const bool ember=held==B::Bow&&survival&&actor.inventory.selected_ember_trail();
        bool retained_shot=false;
        auto publish=[&](const Item_Stack& shot,bool retained=false){
            const bool ok=actor.drops.spawn_thrown(shot,eye,front*speed+glm::vec3(0,held==B::Bow?0.f:1.5f,0),
                false,arrow_damage,false,false,Rime_Archer::Arrow_Mark::None,
                retained?Arrow_Recovery::No_Item:Arrow_Recovery::Normal,
                ember?Ember_Arrow::Shot::Player_Bow:Ember_Arrow::Shot::None);
            if(ok)retained_shot=retained;
            return ok;
        };
        const bool committed=held==B::Bow
            ?actor.inventory.use_bow_ammo_after_commit(Arrow_Ammo::arrow,publish)
            :actor.inventory.use_selected_after_commit(held,[&]{return publish(Item_Stack{held,1});});
        if(committed){
            m_next_projectile_tick=input.tick+(held==B::Bow?10:5);
            if(held==B::Bow&&std::getenv("OPTICRAFT_CMDFILE"))try{
                LOG_INFO("[Strong Draw] Bow released level="+std::to_string(draw_level)
                    +" draw="+std::to_string(bow_power)+" raw="+std::to_string(arrow_damage));
                if(retained_shot)LOG_INFO("[Second Flight] Arrow template retained");
            }catch(...) {}
            if(survival&&held==B::Bow&&actor.inventory.damage_selected_tool(1))
                actor.audio.play(Audio::Sound::ToolBreak,{},.8f,3,true);
            actor.audio.play(Audio::Sound::Throw,eye,.8f,2);
        }
        return true;
    }
    if(usable&&(held==B::Bow||drinking)&&(down||pressed)){blocks.cancel_actions();return true;}
    if(usable&&pressed&&held==B::Wind_Capsule&&actor.player.is_gliding()){
        if(actor.inventory.use_selected_after_commit(held,[&]{return actor.player.boost_airfoil();})){
            actor.audio.play(Audio::Sound::Throw,eye,.5f,2);
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Airfoil] Boost");
        }
        blocks.cancel_actions();
        return true;
    }
    return false;
}

bool Player_Actions::try_spawn_egg(const Input& input, bool usable, Actor actor, Chunk_Manager& chunks,
                                   Mobs_Update& mobs, const std::function<void(const std::string&)>& feedback) {
    const auto eye = input.eye;
    const Block_Types held_egg = actor.inventory.get_selected_block();
    const bool holding_egg = Mobs_Update::is_spawn_egg(held_egg);
    if (holding_egg && input.right_pressed && usable) {
        const glm::vec3 front = input.forward;
        const Raycast_Hit hit = Raycast::cast(eye, front, 6.0f, chunks);
        const glm::vec3 location = hit.hit
            ? glm::vec3(static_cast<float>(hit.place_x) + .5f, static_cast<float>(hit.place_y),
                        static_cast<float>(hit.place_z) + .5f)
            : eye + front * 3.0f;
        const glm::ivec3 cell = glm::ivec3(glm::floor(location));
        const auto clear_resident=[&](int y){
            if(y<Config::world_min_y || y>Config::world_max_y) return false;
            const auto c=chunks.get_chunk_coords_for_world(cell.x,y,cell.z);
            return chunks.is_chunk_loaded(c.x,c.y,c.z) &&
                !get_block_props(chunks.get_block_world(cell.x,y,cell.z)).is_solid;
        };
        if (!clear_resident(cell.y) || !clear_resident(cell.y+1)) {
            feedback("Spawn egg: aim at a loaded space with room for the mob.");
        } else if (actor.inventory.use_selected_after_commit(held_egg,[&]{
                return mobs.spawn_from_egg(held_egg, location, chunks);
            })) {
            actor.audio.play(Audio::Sound::Enchant,location,.65f,2);
            feedback("Spawned: " + get_block_props(held_egg).name);
        }
    }
    return holding_egg;
}

void Player_Actions::step_block_audio(float delta_time, Audio::WorldAudio& audio, Block_Interaction& blocks) {
    if(blocks.take_food_consumed())audio.play(Audio::Sound::Swallow,glm::vec3(0),.7f,2,true);
    if(blocks.get_eat_progress()>0.f){m_audio_eat_timer-=delta_time;if(m_audio_eat_timer<=0.f){audio.play(Audio::Sound::Eat,glm::vec3(0),.6f,2,true);m_audio_eat_timer=.28f;}}else m_audio_eat_timer=0.f;
    if(audio.available()&&blocks.get_break_progress()>0.f){
        m_audio_mining_timer-=delta_time;
        if(m_audio_mining_timer<=0.f){const auto& hit=blocks.get_current_hit();
            if(hit.hit)audio.play(audio_material(hit.block_type),glm::vec3(hit.block_x,hit.block_y,hit.block_z)+glm::vec3(.5f),.32f,1);
            m_audio_mining_timer=.25f;}
    }else m_audio_mining_timer=0.f;
}

void Player_Actions::apply_tool_impulse(const Input& input, Actor actor) {
    if (!input.right_pressed) return;   // edge: только момент нажатия
    if (!input.survival || !actor.player.is_alive() || actor.player.is_riding()) return;
    if (m_tool_impulse_cooldown > 0.0f) return;

    const Item_Stack held = actor.inventory.get_selected_stack();
    if (held.is_empty()) return;
    const Block_Properties& props = get_block_props(held.type);
    // В жидкости берём impulse_speed_water, если он задан (копьё слабо тянет в воде, трезубец сильно).
    const float speed = (actor.player.is_in_liquid() && props.impulse_speed_water >= 0.0f)
        ? props.impulse_speed_water : props.impulse_speed;
    if (speed <= 0.0f) return;

    m_tool_impulse_cooldown = props.impulse_cooldown >= 0.0f ? props.impulse_cooldown : Config::tool_impulse_cooldown;
    actor.player.apply_impulse(input.forward, speed);
    actor.player.add_exhaustion(Config::exhaustion_attack);
    actor.inventory.damage_selected_tool(1);
    actor.audio.play(actor.player.is_in_liquid()?Audio::Sound::Splash:Audio::Sound::Throw,glm::vec3(0),.8f,2,true);

}

void Player_Actions::advance_impulse(float seconds) noexcept {
    m_tool_impulse_cooldown = std::max(0.f, m_tool_impulse_cooldown - seconds);
}

void Player_Actions::start_attack(std::uint64_t tick, double seconds) noexcept {
    m_player_next_attack_tick = tick + std::max(1u, Tick::cooldown_ticks(seconds));
}

Player_Actions::Pose Player_Actions::capture_pose() const noexcept {
    return {m_use_slot, m_use_item, m_bow_charge, m_drink_progress/drink_duration(m_use_item),
            m_shield_guard.progress(), m_shield_guard.hand()==Shield_Guard::Hand::Off};
}

void Player_Actions::interrupt_use() noexcept {
    m_bow_charge = m_drink_progress = 0.f;
    m_use_slot = -1;
    m_use_item = B::Air;
}

void Player_Actions::reset_for_world() noexcept {
    m_player_next_attack_tick = m_next_projectile_tick = 0;
    clear_shield();
    interrupt_use();
}

void Player_Actions::reset_sounds() noexcept {
    m_audio_eat_timer = m_audio_mining_timer = 0.f;
}
