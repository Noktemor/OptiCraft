#include <cstdlib>
#include "utils/logging/Logger.h"
#include "entities/animals/Equine_Food.h"
#include "physics/Surface_Drag.h"
#include "core/game/Tick.h"
#include "world/blocks/Block_Entity.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Physics.h"
#include "utils/configs/Config_Player.h"
#include "entities/animals/Horse.h"
#include "world/chunks/Chunk_Manager.h"
#include "physics/Mob_Fall_World.h"
#include "physics/Mob_Web_Contact.h"
#include "world/blocks/Block_Types.h"
#include "world/crafting/Hay_Bale.h"
#include <algorithm>
#include <cmath>
#include <glm/trigonometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace {
    constexpr float k_pi = 3.14159265f;
    constexpr float k_hitbox_margin = 0.1f;
    constexpr float caravan_follow_speed=5.45f;

    float wrap_pi(float a) {
        while (a > k_pi) a -= 2.0f * k_pi;
        while (a < -k_pi) a += 2.0f * k_pi;
        return a;
    }

    // Шанс, что лошадь «сдастся» при очередном рывке: растёт с каждой неудачной попыткой.
    float taming_success_chance(int attempts) {
        return std::min(0.15f + static_cast<float>(attempts) * 0.10f, 0.95f);
    }

    glm::vec3 forward_of(float yaw) { return glm::vec3(std::sin(yaw), 0.0f, std::cos(yaw)); }
}

Horse::Horse(std::string name,const glm::vec3& spawn_position,bool pack_donkey)
    : Horse(std::move(name),spawn_position,pack_donkey?Equine::Kind::Donkey:Equine::Kind::Horse) {}

Horse::Horse(std::string name,const glm::vec3& spawn_position,Equine::Kind kind)
    : m_ai(std::move(name))
    , m_rng(std::random_device{}()) {
    m_mob.set_position(spawn_position);
    m_equine_kind=kind;
    m_barding_before=spawn_position;
    m_yaw = rand_range(-k_pi, k_pi);
    m_mob.set_yaw_degrees(glm::degrees(m_yaw));
}

bool Horse::load_model(const std::string& glb_path) {
    return m_mob.load(glb_path);
}

bool Horse::load_equine_model(){
    return load_model(m_equine_kind==Equine::Kind::Horse?Equine_Coat::model(m_coat):Equine::model(m_equine_kind));
}

bool Horse::attach_pack(){
    if(!can_attach_pack())return false;
    m_pack_cargo=std::make_shared<Block_Entity>(Block_Entity::make(Block_Entity_Type::Pack_Donkey));
    m_barding_before=get_position();
    return true;
}

bool Horse::restore_pack(const std::vector<Item_Stack>& slots){
    if(slots.size()!=Block_Entity_Slots::pack_donkey||!can_attach_pack())return false;
    auto staged=std::make_shared<Block_Entity>();
    staged->type=Block_Entity_Type::Pack_Donkey;
    staged->slots=slots;
    m_pack_cargo=std::move(staged);
    return true;
}

void Horse::clear_pack_cargo()noexcept{
    if(!m_pack_cargo)return;
    // A panel may still hold the former pointer until its next validation.
    for(auto& item:m_pack_cargo->slots)item={};
    m_pack_cargo.reset();
}

void Horse::seek_towards(const glm::vec3& target) {
    m_seek_target = target;
    m_seek_timer = 0.3f;
}

bool Horse::accepts_food(Block_Types item) {return Equine_Food::accepts(item);}

bool Horse::feed(Block_Types food) {
    if(is_storm()||m_dying||!accepts_food(food)||(is_pack_animal()&&food==Block_Types::Raw_Horse_Meat))return false;
    const auto nutrition=Equine_Food::nutrition(food);
    const float hp=std::min(max_health(),m_health+nutrition.health);
    const float age=std::max(0.f,m_breeding.grow_left-nutrition.growth);
    // Evaluate eligibility BEFORE growth. A foal reaching adulthood from the
    // same bite cannot enter love; mules gain nutrition but remain sterile.
    const bool love=Equine::fertile(m_equine_kind)&&m_breeding.can_be_fed()&&
        (Equine_Food::legacy_breeding(food)||(m_tamed&&Equine_Food::golden_apple(food)));
    if(hp<=m_health&&age>=m_breeding.grow_left&&!love)return false;
    m_health=hp;m_breeding.grow_left=age;
    if(love){m_last_food=food;m_breeding.start_love();}
    m_ai.enter_state(Horse_State::Happy);
    return true;
}

bool Horse::feed_hay() noexcept {
    if(m_dying||is_storm())return false;
    const float hp=std::min(max_health(),m_health+Hay_Bale::equine_heal);
    const float age=std::max(0.f,m_breeding.grow_left-Hay_Bale::equine_growth_seconds);
    if(hp<=m_health&&age>=m_breeding.grow_left)return false;
    m_health=hp;
    m_breeding.grow_left=age;
    // No love, temper or m_last_food mutation; mules can benefit as well.
    // The normal simulation update publishes the new body scale.
    return true;
}

bool Horse::force_breeding() noexcept {
    if(!Equine::fertile(m_equine_kind)||m_dying||!m_breeding.can_be_fed())return false;
    m_last_food=Block_Types::Air; // diagnostics never emulate Golden Carrot feeding
    m_breeding.start_love();
    return true;
}

float Horse::rand01() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(m_rng); }
float Horse::rand_range(float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(m_rng); }

const char* Horse::animation_name_for_state(Horse_State state) {
    switch (state) {
        case Horse_State::Wander:
        case Horse_State::Flee:
        case Horse_State::Scared: return "Walk";
        case Horse_State::Graze:  return "Eat";
        case Horse_State::Sleep:  return "Sleep";
        case Horse_State::Happy:  return "Happy";
        default:                  return "Idle";
    }
}

bool Horse::collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager,bool require_resident) const {
    if(require_resident){
        for(float coordinate:{position.x,position.y,position.z})
            if(!std::isfinite(coordinate)||std::abs(coordinate)>16'000'000.f)return true;
    }
    constexpr float epsilon = 0.001f;
    const float half_width = Config::horse_width * 0.5f;

    const int min_x = static_cast<int>(std::floor(position.x - half_width + epsilon));
    const int max_x = static_cast<int>(std::floor(position.x + half_width - epsilon));
    const int min_y = static_cast<int>(std::floor(position.y + epsilon));
    const int max_y = static_cast<int>(std::floor(position.y + Config::horse_height - epsilon));
    const int min_z = static_cast<int>(std::floor(position.z - half_width + epsilon));
    const int max_z = static_cast<int>(std::floor(position.z + half_width - epsilon));

    for (int y = min_y; y <= max_y; ++y) {
        for (int z = min_z; z <= max_z; ++z) {
            for (int x = min_x; x <= max_x; ++x) {
                if(require_resident){
                    const auto key=chunk_manager.get_chunk_coords_for_world(x,y,z);
                    if(!chunk_manager.is_chunk_loaded(key.x,key.y,key.z))return true;
                }
                if (Bed_Collision::solid(chunk_manager,x,y,z,position,half_width,half_width,Config::horse_height)) return true;
            }
        }
    }
    return false;
}

// ---------------------------------------------------------------------------------------
//  Хитбокс / урон
// ---------------------------------------------------------------------------------------
void Horse::compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const {
    const glm::vec3& p = m_mob.get_position();
    const float half = Config::horse_width * 0.5f;
    out_min = glm::vec3(p.x - half, p.y, p.z - half);
    out_max = glm::vec3(p.x + half, p.y + Config::horse_height, p.z + half);

    glm::vec3 lo, hi;
    if (!m_mob.get_local_bounds(lo, hi)) {
        out_min -= glm::vec3(k_hitbox_margin);
        out_max += glm::vec3(k_hitbox_margin);
        return;
    }

    const float scale = m_mob.get_scale();
    const glm::mat4 rot = glm::rotate(glm::mat4(1.0f), glm::radians(m_mob.get_yaw_degrees()), glm::vec3(0.0f, 1.0f, 0.0f));
    glm::vec3 wmin(1e30f), wmax(-1e30f);
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 corner((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
        const glm::vec3 w = glm::vec3(rot * glm::vec4(corner * scale, 1.0f)) + p;
        wmin = glm::min(wmin, w);
        wmax = glm::max(wmax, w);
    }
    out_min = wmin - glm::vec3(k_hitbox_margin);
    out_max = wmax + glm::vec3(k_hitbox_margin);
}

glm::vec3 Horse::get_hitbox_min() const { glm::vec3 lo, hi; compute_hitbox(lo, hi); return lo; }
glm::vec3 Horse::get_hitbox_max() const { glm::vec3 lo, hi; compute_hitbox(lo, hi); return hi; }

bool Horse::take_drowning_damage(float amount,Death_Admission admission) {
    if (m_dying || amount <= 0.0f) return false;
    amount*=m_effects.damage_factor();
    if(m_health-amount<=0.f&&!admission())return false;
    m_health -= amount;
    m_hurt_flash_timer = 0.4f;
    if (m_health <= 0.0f) {
        kill();
        return true;
    }
    return false;
}

bool Horse::take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission) {
    if (m_dying || amount <= 0.0f || m_invulnerable_timer > 0.0f) return false;

    amount=Horse_Barding::damage_after(amount*m_effects.damage_factor(),m_barding);
    if (m_health - amount <= 0.f && !admission()) return false;
    m_health -= amount;
    m_rider_jump_origin.reset();
    m_invulnerable_timer = Config::horse_invulnerable_seconds;
    m_hurt_flash_timer = 0.4f;

    glm::vec3 away = m_mob.get_position() - attacker_position;
    away.y = 0.0f;
    if (glm::length(away) < 0.001f) away = glm::vec3(1.0f, 0.0f, 0.0f);
    away = glm::normalize(away);

    m_knockback = away * 5.0f;
    m_vertical_velocity = 4.0f;
    m_on_ground = false;

    if (m_health <= 0.0f) {
        kill();
        return true;
    }

    // OnHorseDamaged из гайда: страх на максимум и паническое бегство от обидчика.
    m_ai.set_fear(100.0f);
    m_ai.add_fear(0.0f, attacker_position);
    if (!m_has_rider) m_ai.enter_state(Horse_State::Flee);
    return false;
}

// ---------------------------------------------------------------------------------------
//  Нападение
// ---------------------------------------------------------------------------------------
float Horse::compute_attack_damage() const {
    if (m_breeding.is_baby()) return 0.0f;
    const float damage = Config::horse_attack_damage + get_speed() * Config::horse_attack_speed_bonus;
    return std::min(damage, Config::horse_attack_max_damage);
}

bool Horse::can_attack() const {
    return !m_dying && !m_breeding.is_baby() && m_attack_cooldown <= 0.0f;
}

Horse_Attack_Result Horse::attack(const glm::vec3& target_min, const glm::vec3& target_max) {
    Horse_Attack_Result result;
    if (!can_attack()) return result;

    const glm::vec3 p = m_mob.get_position();
    const glm::vec3 closest = glm::clamp(p + glm::vec3(0.0f, Config::horse_height * 0.5f, 0.0f),
                                         target_min, target_max);
    const glm::vec3 centre = p + glm::vec3(0.0f, Config::horse_height * 0.5f, 0.0f);
    if (glm::length(closest - centre) > Config::horse_attack_reach) return result;

    glm::vec3 dir = 0.5f * (target_min + target_max) - p;
    dir.y = 0.0f;
    if (glm::length(dir) < 0.001f) dir = forward_of(m_yaw);
    dir = glm::normalize(dir);

    result.hit = true;
    result.damage = compute_attack_damage();
    result.knockback = dir * Config::horse_attack_knockback + glm::vec3(0.0f, 4.0f, 0.0f);

    m_attack_cooldown = std::max(1u, Tick::cooldown_ticks(Config::horse_attack_cooldown));
    m_yaw = std::atan2(dir.x, dir.z); // морда к цели
    return result;
}

Horse_Attack_Result Horse::attack(const glm::vec3& target_position) {
    const glm::vec3 half(0.3f, 0.9f, 0.3f); // примерно габариты игрока вокруг точки
    return attack(target_position - half, target_position + half);
}

// ---------------------------------------------------------------------------------------
//  Посадка / высадка
// ---------------------------------------------------------------------------------------
bool Horse::mount() {
    if (m_dying || m_has_rider || leash) return false;

    m_has_rider = true;
    m_jump_charge.reset();
    m_sprinting = false;
    m_throw_request = false;
    m_taming_time = 0.0f;
    m_ride_velocity = glm::vec3(0.0f);
    m_knockback = glm::vec3(0.0f);
    m_ai.set_fear(0.0f);
    m_ai.enter_state(m_tamed ? Horse_State::Ridden : Horse_State::Taming);
    return true;
}

void Horse::dismount(const glm::vec3& rider_position) {
    if (!m_has_rider) return;
    m_has_rider = false;
    m_jump_charge.reset();
    m_seat_shake = glm::vec3(0.0f);
    m_drifting = false;
    m_sprinting = false;
    m_ride_velocity *= 0.3f; // пусть немного докатится

    if (m_tamed) {
        m_ai.enter_state(Horse_State::Idle);
    } else {
        // Дикая, сбросившая всадника: испугана и убегает от него.
        m_ai.add_fear(60.0f, rider_position);
        m_ai.enter_state(Horse_State::Scared);
    }
}

glm::vec3 Horse::get_seat_position() const {
    return m_mob.get_position() + glm::vec3(0.0f, Config::horse_seat_height, 0.0f) + m_seat_shake;
}

void Horse::finish_taming() {
    m_tamed = true;
    m_taming_progress = 1.0f;
    m_seat_shake = glm::vec3(0.0f);
    m_ride_velocity *= 0.3f;
    m_ai.set_fear(0.0f);
    m_ai.enter_state(Horse_State::Ridden);
}

void Horse::turn_towards(float target_yaw, float max_rate, float dt) {
    const float d = wrap_pi(target_yaw - m_yaw);
    const float step = std::clamp(d, -max_rate * dt, max_rate * dt);
    m_yaw += step;
    m_yaw_rate = dt > 0.0f ? step / dt : 0.0f;
}

// ---------------------------------------------------------------------------------------
//  Восприятие игрока (UpdateHorsePerception из гайда)
// ---------------------------------------------------------------------------------------
void Horse::update_perception(float dt, const Horse_Context& context) {
    if (m_tamed || !context.player_alive) return; // своих не боится, а следует за ними в update_free_motion

    const float dist = glm::length(context.player_position - m_mob.get_position());
    if (dist < 4.0f && !context.player_sneaking) {
        m_ai.add_fear(50.0f * dt, context.player_position);
        if (m_ai.get_fear() > 40.0f && !Horse_AI::is_urgent(m_ai.get_state())) {
            m_ai.enter_state(Horse_State::Scared);
        }
    }
}

// ---------------------------------------------------------------------------------------
//  Движение без всадника
// ---------------------------------------------------------------------------------------
void Horse::update_free_motion(float dt, const Horse_Context& context, const Chunk_Manager& world, Mob_Nav::System* nav) {
    const Horse_State state = m_ai.get_state();
    const glm::vec3 pos = m_mob.get_position();

    glm::vec3 desired(0.0f);
    float turn_rate = 2.5f;
    m_nav_jump_requested = false;
    auto route_to = [&](glm::vec3 target, int priority) -> glm::vec3 {
        glm::vec3 direct=target-pos;
        direct.y=0.0f;
        if (!nav) return glm::length(direct)>0.001f ? glm::normalize(direct) : glm::vec3(0.0f);
        const auto steering=m_navigation_agent.steer(*nav,world,dt,pos,target,
                                                     Config::horse_width,Config::horse_height,Mob_Nav::Travel::Ground,priority);
        m_nav_jump_requested=steering.jump;
        return steering.direction;
    };

    if (state != m_last_state) {
        m_has_wander_target = false;
        m_last_state = state;
    }

    // Хозяйка рядом — подходит и смотрит на него (как в гайде, раздел 4).
    const glm::vec3 to_player = context.player_position - pos;
    const float player_dist = glm::length(glm::vec3(to_player.x, 0.0f, to_player.z));
    const bool follow_owner = m_tamed && context.player_alive && player_dist < 8.0f &&
                              (state == Horse_State::Idle || state == Horse_State::Wander || state == Horse_State::Happy);

    const bool seeking = m_seek_timer > 0.0f;
    // Пауки рядом — бежит к ним (кроме паники и страха).
    const bool hunting = context.prey_valid && state != Horse_State::Flee && state != Horse_State::Scared;
    if(leash){
        if(m_lead_goal&&Animal_Lead::pull(pos,*m_lead_goal)){
            const auto heading=route_to(*m_lead_goal,1);
            if(glm::length(heading)>.01f){
                turn_towards(std::atan2(heading.x,heading.z),3.5f,dt);
                desired=forward_of(m_yaw)*Config::horse_walk_speed*1.5f;
            }
        }
    }else if (seeking && state != Horse_State::Flee && state != Horse_State::Scared) {
        const glm::vec3 to_mate(m_seek_target.x - pos.x, 0.0f, m_seek_target.z - pos.z);
        if (glm::length(to_mate) > 0.05f) {
            const glm::vec3 heading=route_to(m_seek_target,2);
            if (glm::length(heading)>0.01f) turn_towards(std::atan2(heading.x,heading.z),3.5f,dt);
            desired = forward_of(m_yaw) * Config::horse_walk_speed * 1.8f;
        }
    } else if (hunting) {
        const glm::vec3 prey_center = 0.5f * (context.prey_min + context.prey_max);
        const glm::vec3 to_prey(prey_center.x - pos.x, 0.0f, prey_center.z - pos.z);
        if (glm::length(to_prey) > 0.05f) {
            const glm::vec3 heading=route_to(prey_center,0);
            if (glm::length(heading)>0.01f) turn_towards(std::atan2(heading.x,heading.z),4.0f,dt);
            desired = forward_of(m_yaw) * Config::horse_walk_speed * 2.0f;
        }
    } else if (follow_owner) {
        const glm::vec3 heading=route_to(context.player_position,1);
        if (glm::length(heading)>0.01f) turn_towards(std::atan2(heading.x,heading.z),3.0f,dt);
        if (player_dist > 2.5f) desired = forward_of(m_yaw) * 2.2f;
    } else if (state == Horse_State::Wander) {
        if (!m_has_wander_target) {
            m_wander_target = pos + glm::vec3(rand_range(-10.0f, 10.0f), 0.0f, rand_range(-10.0f, 10.0f));
            m_has_wander_target = true;
        }
        const glm::vec3 to_target = glm::vec3(m_wander_target.x - pos.x, 0.0f, m_wander_target.z - pos.z);
        if (glm::length(to_target) < 0.7f) {
            m_has_wander_target = false; // дошла — в следующем кадре выберет новую точку
        } else {
            const glm::vec3 heading=route_to(m_wander_target,4);
            if (glm::length(heading)>0.01f) turn_towards(std::atan2(heading.x,heading.z),turn_rate,dt);
            desired = forward_of(m_yaw) * Config::horse_walk_speed;
        }
    } else if (state == Horse_State::Flee || state == Horse_State::Scared) {
        glm::vec3 away = pos - m_ai.get_fear_source();
        away.y = 0.0f;
        if (glm::length(away) < 0.01f) away = forward_of(m_yaw);
        away = glm::normalize(away);
        const glm::vec3 heading=route_to(pos+away*14.0f,0);
        if (glm::length(heading)>0.01f) turn_towards(std::atan2(heading.x,heading.z),state == Horse_State::Flee ? 5.0f : 3.0f,dt);
        desired = forward_of(m_yaw) * (state == Horse_State::Flee ? Config::horse_flee_speed : 2.0f);
    } else if (state == Horse_State::Idle) {
        // Оглядывается, как в гайде: лёгкое покачивание курса.
        m_yaw += std::sin(m_ai.get_state_time() * 0.7f) * 0.15f * dt;
    } else if (state == Horse_State::Happy) {
        // Радуется: подпрыгивает на месте.
        m_hop_timer -= dt;
        if (m_hop_timer <= 0.0f && m_on_ground) {
            m_vertical_velocity = 5.0f;
            m_on_ground = false;
            m_hop_timer = 0.8f;
        }
    }

    // Плавный разгон/торможение к желаемой скорости.
    const float k = 1.0f - std::exp(-6.0f * dt);
    m_ride_velocity += (desired - m_ride_velocity) * k;
    m_yaw_rate *= std::exp(-8.0f * dt);
}

void Horse::update_caravan_motion(float dt,const Horse_Context& context,const Chunk_Manager& world,Mob_Nav::System* nav){
    m_nav_jump_requested=false;
    const auto stop=[&](){
        // Actual knockback/current/gravity remain separate.
        m_ride_velocity=glm::vec3(0.f);
        m_yaw_rate*=std::exp(-8.f*dt);
    };
    if(!nav||!context.caravan_goal){
        m_navigation_agent.reset();m_caravan_route_seen=false;
        stop();return;
    }
    const auto pos=get_position(),goal=*context.caravan_goal;
    const auto leg_to=[&](glm::vec3 target,float limit,float max_leg){
        const auto offset=glm::vec3(target.x-pos.x,0.f,target.z-pos.z);
        const float distance=glm::length(offset);
        if(!std::isfinite(distance)||distance<.0005f||distance>max_leg||
           !std::isfinite(target.y)||std::abs(target.y-pos.y)>.18f)return false;
        // Short flat legs (including a FIFO breadcrumb inside Agent's .7
        // arrival radius) can move only with resident body + ground support
        // at every sample. This never uses Agent's unverified direct estimate.
        const int steps=std::max(1,int(std::ceil(distance/.10f)));
        for(int i=0;i<=steps;++i){
            const auto sample=pos+offset*(float(i)/float(steps));
            if(collides_at(sample,world,true)||
               !nav->passable(world,sample,Config::horse_width,Config::horse_height,Mob_Nav::Travel::Ground))return false;
        }
        const auto direction=offset/distance;
        const float speed=std::min(limit,distance/std::max(dt,.001f));
        const float previous=std::clamp(glm::dot(m_ride_velocity,direction),0.f,limit);
        const float pace=std::min(speed,std::lerp(previous,limit,1.f-std::exp(-10.f*dt)));
        m_ride_velocity=direction*pace;
        turn_towards(std::atan2(direction.x,direction.z),4.f,dt);
        return true;
    };
    if(leg_to(goal,caravan_follow_speed,1.85f)){
        // No pending stale path may override a subsequent observed short leg.
        m_navigation_agent.reset();
        return;
    }
    const auto steering=m_navigation_agent.steer(*nav,world,dt,pos,goal,
                                                Config::horse_width,Config::horse_height,Mob_Nav::Travel::Ground,1);
    const auto course=glm::vec3(steering.direction.x,0.f,steering.direction.z);
    const float length2=glm::dot(course,course);
    if(!steering.has_route||!std::isfinite(length2)||length2<.0001f){
        // A tight corner can leave the horse a few centimetres off the voxel
        // centre after the last accepted waypoint. Recenter through the same
        // body/support sweep, only following prior confirmed navigation.
        const glm::vec3 centre{std::floor(pos.x)+.5f,pos.y,std::floor(pos.z)+.5f};
        if(m_caravan_route_seen&&leg_to(centre,.9f,.23f))return;
        stop();return;
    }
    m_caravan_route_seen=true;
    const auto direction=course/std::sqrt(length2);
    const float target=std::min(std::sqrt(length2),1.f)*caravan_follow_speed;
    const float along=std::clamp(glm::dot(m_ride_velocity,direction),0.f,caravan_follow_speed);
    m_ride_velocity=direction*std::lerp(along,target,1.f-std::exp(-8.f*dt));
    turn_towards(std::atan2(direction.x,direction.z),4.f,dt);
    m_nav_jump_requested=steering.jump;
}

// ---------------------------------------------------------------------------------------
//  Приручение (UpdateTaming из гайда, вариант с растущим шансом по числу попыток)
// ---------------------------------------------------------------------------------------
void Horse::update_taming_motion(float dt) {
    m_taming_time += dt;

    // Брыкается: рывки вперёд, случайные повороты, подскоки.
    m_yaw += rand_range(-1.0f, 1.0f) * 4.0f * dt;
    m_yaw_rate = rand_range(-3.0f, 3.0f);
    const float bucking_speed = 1.5f + 1.5f * (0.5f + 0.5f * std::sin(m_taming_time * 9.0f));
    m_ride_velocity = forward_of(m_yaw) * bucking_speed;
    if (m_on_ground && rand01() < 1.6f * dt) {
        m_vertical_velocity = 4.5f;
        m_on_ground = false;
    }

    // Игрока трясёт.
    m_seat_shake = glm::vec3(rand_range(-0.07f, 0.07f), rand_range(-0.05f, 0.05f), rand_range(-0.07f, 0.07f));

    m_taming_progress += dt / Config::horse_taming_seconds;

    // Рывок-попытка сбросить: начинается не сразу, чтобы у игрока был шанс удержаться.
    if (m_taming_time > 1.0f && rand01() < (0.4f + m_taming_progress * 0.3f) * dt) {
        if (rand01() < taming_success_chance(m_taming_attempts)) {
            finish_taming();
        } else {
            ++m_taming_attempts;
            m_throw_request = true;
        }
        return;
    }

    if (m_taming_progress >= 1.0f) finish_taming();
}

// ---------------------------------------------------------------------------------------
//  Езда + дрифт
// ---------------------------------------------------------------------------------------
void Horse::update_riding_motion(float dt, const Horse_Ride_Input& input,float caravan_cap) {
    m_seat_shake = glm::vec3(0.0f);

    // Характер лошади влияет на управление: уставшая медленнее разгоняется, напуганная хуже слушается.
    const float energy_factor = 0.5f + 0.5f * (m_ai.get_energy() / 100.0f);
    const float fear_factor = 1.0f - 0.5f * (m_ai.get_fear() / 100.0f);

    // Hold to charge; a release publishes exactly one grounded jump.
    if(const auto charge=m_jump_charge.advance(dt,input.controls_active,m_on_ground,input.jump,input.jump_held)){
        m_vertical_velocity=Horse_Jump_Charge::speed(*charge,Equine_Jump_Profile::maximum_speed(Config::horse_ride_jump_speed,m_jump_grade))*m_effects.jump_factor();
        m_rider_jump_origin=m_mob.get_position().y;
        m_on_ground=false;
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Horse] Charged jump "+std::to_string(*charge)+" speed "+std::to_string(m_vertical_velocity));
    }

    // Бег: клик Ctrl переключает; без W бег сам выключается (бегут только вперёд).
    if (input.sprint_toggle) m_sprinting = !m_sprinting;
    if (input.throttle <= 0.0f) m_sprinting = false;

    const float speed_before = glm::length(m_ride_velocity);
    const bool can_drift = input.handbrake && speed_before > Config::horse_drift_min_speed;

    // --- Руль: нос поворачивается к желаемому курсу; на ручнике поворот резче ---
    float applied_turn = 0.0f;
    if (glm::length(input.wish_dir) > 0.01f) {
        const float target_yaw = std::atan2(input.wish_dir.x, input.wish_dir.z);
        const float diff = wrap_pi(target_yaw - m_yaw);
        float turn_rate = Config::horse_ride_turn_rate * fear_factor / (1.0f + speed_before * 0.06f);
        if (can_drift) turn_rate *= Config::horse_drift_turn_multiplier;
        applied_turn = std::clamp(diff, -turn_rate * dt, turn_rate * dt);
        m_yaw += applied_turn;
    }
    m_yaw_rate = dt > 0.0f ? applied_turn / dt : 0.0f;

    // --- Разложение скорости на «вдоль носа» и боковую ---
    const glm::vec3 forward = forward_of(m_yaw);
    float speed_along = glm::dot(m_ride_velocity, forward);
    glm::vec3 lateral = m_ride_velocity - forward * speed_along;

    // --- Газ / тормоз ---
    const float max_forward = Config::horse_ride_max_speed * Equine::pace(m_equine_kind) * Equine_Attribute_Profile::speed_scale(m_attribute_profile) * energy_factor * m_effects.speed_factor() *
                              (m_sprinting ? Config::horse_sprint_speed_multiplier : 1.0f);
    const float accel_scale = input.handbrake ? 0.5f : 1.0f;
    if (input.throttle > 0.0f) {
        if (speed_along < max_forward) {
            speed_along = std::min(speed_along + Config::horse_ride_accel * energy_factor * accel_scale * dt, max_forward);
        }
    } else if (input.throttle < 0.0f) {
        if (speed_along > 0.0f) {
            speed_along = std::max(0.0f, speed_along - Config::horse_ride_brake * dt);
        } else {
            speed_along = std::max(speed_along - Config::horse_ride_accel * 0.5f * dt, -Config::horse_ride_reverse_speed);
        }
    } else {
        speed_along *= std::exp(-2.5f * dt); // отпустила газ — сама замедляется
    }
    if (input.handbrake) speed_along *= std::exp(-0.25f * dt); // дрифт понемногу гасит скорость

    // --- Сцепление: боковое скольжение перетекает в движение вперёд (сохраняя почти всю скорость) ---
    const float grip = can_drift || (input.handbrake && glm::length(lateral) > 1.0f)
                           ? Config::horse_drift_grip : Config::horse_ride_grip;
    const float grip_k = 1.0f - std::exp(-grip * dt);
    const glm::vec3 transferred = lateral * grip_k;
    lateral -= transferred;
    speed_along += (speed_along >= 0.0f ? 1.0f : -1.0f) * glm::length(transferred) * 0.85f;
    // Перетекание бокового скольжения в ход может слегка перебрать скорость — режем; на ручнике
    // допускаем небольшой перебор (+10%), чтобы дрифт не «душил» лошадь у потолка скорости.
    speed_along = std::clamp(speed_along, -Config::horse_ride_reverse_speed,
                             input.handbrake ? max_forward * 1.1f : max_forward);

    m_ride_velocity = forward * speed_along + lateral;
    if(std::isfinite(caravan_cap)&&caravan_cap>0.f){
        // Include lateral drift and counter the later positive speed factor.
        // External knockback and water currents are not player throttle.
        const float limit=caravan_cap/std::max(1.f,m_effects.speed_factor());
        const float speed=glm::length(m_ride_velocity);
        if(speed>limit)m_ride_velocity*=limit/speed;
    }
    m_drifting = (input.handbrake && speed_before > Config::horse_drift_min_speed * 0.75f) ||
                 glm::length(lateral) > 3.0f;

    // --- Усталость от езды ---
    const float sprint_drain = m_sprinting ? Config::horse_sprint_energy_multiplier : 1.0f;
    m_ai.drain_energy(glm::length(m_ride_velocity) * Config::horse_ride_energy_drain * sprint_drain * dt);
}

// ---------------------------------------------------------------------------------------
//  Физика: коллизии, гравитация, прыжок через уступ
// ---------------------------------------------------------------------------------------
void Horse::integrate(float dt, const Chunk_Manager& chunk_manager,bool caravan_motion) {
    glm::vec3 position = m_mob.get_position();

    // Вода: лошадь плывёт (всплывает), течение сносит её, воздух тратится под водой.
    const Liquid_Physics::Sample wet = Liquid_Physics::sample(chunk_manager, position, Config::horse_height);
    if(wet.body_in_liquid){m_fall.clear();m_rider_jump_origin.reset();}
    else if(!m_on_ground)Mob_Fall::observe_world(m_fall,chunk_manager,position,Config::horse_height,false);
    else m_fall.observe(position.y);
    if (const int events = m_breath.tick_resident(dt, wet.head_resident, wet.head_in_liquid&&!m_effects.has(Status_Effect::Water_Breathing), Config::breath_max_seconds)) {
        m_motion_death.damage(*this,static_cast<float>(events) * Config::drown_damage);
        if(m_dying||m_motion_death.pending())return;
    }
    if (wet.body_in_liquid) {
        m_vertical_velocity = Liquid_Physics::swim_vertical_velocity(wet, true, false, m_vertical_velocity, dt);
    } else {
        m_vertical_velocity = std::max(Config::mob_max_fall_speed, m_vertical_velocity + Config::mob_gravity * dt);
    }

    glm::vec3 horizontal = m_ride_velocity + m_knockback;
    const float surface=Surface_Drag::moving(chunk_manager,position,m_on_ground,horizontal);
    if(caravan_motion){
        auto drive=m_ride_velocity*m_effects.speed_factor();
        const float speed=glm::length(drive);
        if(speed>caravan_follow_speed)drive*=caravan_follow_speed/speed;
        horizontal=(drive+m_knockback*m_effects.speed_factor())*Liquid_Physics::horizontal_drag(wet)*surface+wet.flow;
    }else{
        horizontal=horizontal*Liquid_Physics::horizontal_drag(wet)*m_effects.speed_factor()*surface+wet.flow;
    }
    horizontal*=Mob_Web_Contact::horizontal_factor(chunk_manager,position,Config::horse_height);
    m_knockback *= std::exp(-6.0f * dt);
    if (glm::length(m_knockback) < 0.05f) m_knockback = glm::vec3(0.0f);

    bool blocked=false;
    const auto delta=horizontal*dt;
    const auto horizontal_steps=caravan_motion
        ? std::max(1,int(std::ceil(std::max(std::abs(delta.x),std::abs(delta.z))/.20f))) : 1;
    for(int step=0;step<horizontal_steps;++step)for(int axis:{0,2}){
        auto target=position;target[axis]+=delta[axis]/float(horizontal_steps);
        if(!collides_at(target,chunk_manager,caravan_motion))position[axis]=target[axis];
        else if(std::abs(horizontal[axis])>.01f){blocked=true;m_ride_velocity[axis]=0.f;}
    }

    // A normal horse can jump on bump. The caravan uses only the
    // pathfinder's admitted higher waypoint to initiate an obstacle jump.
    if (((!caravan_motion&&blocked) || m_nav_jump_requested) && m_on_ground &&
        glm::length(horizontal) > 0.8f && !m_dying) {
        m_vertical_velocity = 7.0f*m_effects.jump_factor();
        m_on_ground = false;
    }

    const float rise=Mob_Web_Contact::vertical_delta(chunk_manager,position,Config::horse_height,dt,m_vertical_velocity,m_fall);
    const auto vertical_steps=caravan_motion?std::max(1,int(std::ceil(std::abs(rise)/.20f))):1;
    for(int step=0;step<vertical_steps;++step){
        const auto target=position+glm::vec3(0.f,rise/float(vertical_steps),0.f);
        if(m_vertical_velocity<0.f&&!m_on_ground){
            const auto hit=Mob_Fall::world_contact(chunk_manager,position,target.y,Config::horse_width*.5f,
                [&](float y){return !collides_at({position.x,y,position.z},chunk_manager,true);});
            if(hit){
                position.y=hit->surface+Mob_Fall::epsilon;m_mob.set_position(position);
                const auto impact=Mob_Fall::impact(m_fall,chunk_manager,*hit,position,Config::horse_height,m_vertical_velocity,wet.body_in_liquid,!is_baby());
                m_vertical_velocity=impact.rebound;m_on_ground=impact.rebound<=0.f;
                int damage=impact.damage;
                if(m_rider_jump_origin&&damage>0){
                    // Retain real impact for bounce and farmland, but an
                    // unhindered controlled jump cannot injure its own mount.
                    // Landing far below takeoff still produces fall damage.
                    Mob_Fall::State takeoff;
                    takeoff.peak=*m_rider_jump_origin;
                    damage=std::min(damage,takeoff.land(hit->surface,hit->support));
                }
                m_rider_jump_origin.reset();
                if(damage>0)m_motion_death.damage(*this,float(damage));
                if(m_dying||m_motion_death.pending())return;
                break;
            }
        }
        if(collides_at(target,chunk_manager,caravan_motion)){
            if(m_vertical_velocity<0.f){m_on_ground=true;m_fall.clear();m_rider_jump_origin.reset();}
            m_vertical_velocity=0.f;
            break;
        }
        position.y=target.y;
        m_on_ground=false;
        Mob_Fall::observe_world(m_fall,chunk_manager,position,Config::horse_height,false);
    }

    m_mob.set_position(position);
}

// ---------------------------------------------------------------------------------------
//  Главный апдейт
// ---------------------------------------------------------------------------------------
void Horse::tick_breeding(float dt){
    if(m_dying)return;
    m_breeding.update(dt);
    m_mob.set_scale(m_breeding.size_factor()*Equine::visual_scale(m_equine_kind));
}
void Horse::update(float dt, const Chunk_Manager& chunk_manager,
                   const Horse_Context& context, const Horse_Ride_Input& ride_input, Mob_Nav::System* nav, bool advance_age,bool defer_motion_death) {
    m_motion_death.begin(defer_motion_death);
    m_barding_before=m_mob.get_position();
    const int regen_ticks = m_effects.update(dt);
    if (!m_dying && regen_ticks > 0) m_health = std::min(max_health(), m_health + static_cast<float>(regen_ticks));
    if(const int poison=m_effects.take_poison_ticks();!m_dying&&poison>0&&m_health>1.f)m_health=std::max(1.f,m_health-float(poison));
    if (m_dying) {
        m_death_timer += dt;
        const float fall_t = std::clamp(m_death_timer / (Config::horse_death_seconds * 0.75f), 0.0f, 1.0f);
        m_mob.set_roll_pivot_height(Config::horse_width * 0.5f);
        m_mob.set_roll_degrees(90.0f * fall_t * fall_t);
        m_mob.set_hurt_flash(0.8f);
        m_mob.update(dt);
        return;
    }

    m_invulnerable_timer = std::max(0.0f, m_invulnerable_timer - dt);
    if (m_attack_cooldown > 0) --m_attack_cooldown;
    m_hurt_flash_timer = std::max(0.0f, m_hurt_flash_timer - dt);
    m_mob.set_hurt_flash(m_hurt_flash_timer / 0.4f);
    if(advance_age)tick_breeding(dt);
    else m_mob.set_scale(m_breeding.size_factor()*Equine::visual_scale(m_equine_kind));
    m_seek_timer = std::max(0.0f, m_seek_timer - dt);

    // 1. Мозг.
    if (m_has_rider) {
        m_ai.update_rider(dt);
    } else {
        update_perception(dt, context);
        m_ai.update_free(dt);
    }

    // 2. Желаемое движение. Fear retains the original emergency behavior.
    const auto state=m_ai.get_state();
    const bool controlled=context.caravan_active&&!leash&&!m_has_rider&&m_tamed&&is_pack_animal()&&
        !is_baby()&&m_pack_cargo&&state!=Horse_State::Flee&&state!=Horse_State::Scared;
    if(controlled!=m_caravan_motion){
        m_navigation_agent.reset();
        m_caravan_motion=controlled;
        m_caravan_route_seen=false;
    }
    if (m_has_rider) {
        m_nav_jump_requested=false;
        m_navigation_agent.reset();
        if (m_ai.get_state() == Horse_State::Taming) {m_jump_charge.reset();update_taming_motion(dt);}
        else update_riding_motion(dt,can_control_rider()?ride_input:Horse_Ride_Input{},context.caravan_ride_cap);
    } else {
        m_drifting = false;
        if(controlled)update_caravan_motion(dt,context,chunk_manager,nav);
        else update_free_motion(dt, context, chunk_manager, nav);
    }

    // 2b. Удар по пауку, если он в досягаемости (без всадника, не в панике).
    if (!m_has_rider && !leash && !controlled && context.prey_valid && !Horse_AI::is_urgent(m_ai.get_state())) {
        m_pending_attack = attack(context.prey_min, context.prey_max);
    }

    // 3. Физика мира.
    integrate(dt, chunk_manager,controlled);
    if(m_dying||m_motion_death.pending()){m_pending_attack={};return;}

    // 4. Визуал: курс и наклон корпуса (в повороте — внутрь, в дрифте — сильнее).
    m_mob.set_yaw_degrees(glm::degrees(m_yaw));
    const float lean_gain = m_drifting ? 9.0f : 4.0f;
    const float target_roll = m_has_rider ? -std::clamp(m_yaw_rate * lean_gain, -24.0f, 24.0f) : 0.0f;
    m_roll += (target_roll - m_roll) * (1.0f - std::exp(-10.0f * dt));
    m_mob.set_roll_pivot_height(Config::horse_height * 0.5f);
    m_mob.set_roll_degrees(m_roll);

    // Клипы движения и отдыха; у всадника шаг определяется фактической скоростью.
    const bool motion_clip=controlled||m_has_rider;
    const char* animation=motion_clip?(glm::length(m_ride_velocity)>.20f?"Walk":"Idle"):
        animation_name_for_state(m_ai.get_state());
    if (m_mob.has_animation(animation)) m_mob.play_animation(animation);
    else if(is_storm()&&m_mob.has_animation("Idle"))m_mob.play_animation("Idle");
    m_mob.update(dt);
}

void Horse::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const {
    m_mob.render(shader, view, projection, ambient_intensity);
}

void Horse::on_nearby_threat(const glm::vec3& attacker, bool witnessed_kill) {
    if (m_dying || m_has_rider) return;
    m_seek_timer = 0.0f;
    m_ai.add_fear(witnessed_kill ? 90.0f : 40.0f, attacker);
    // A kill takes precedence over grazing, hunting and breeding.
    m_ai.enter_state(witnessed_kill ? Horse_State::Flee : Horse_State::Scared);
}

void Horse::restore_tamed(float hp,float yaw,const Breeding_State& breeding,Block_Types last,Block_Types a,Block_Types b) {
    m_tamed=true;m_saddled=false;m_taming_progress=1.f;m_has_rider=false;m_rider_jump_origin.reset();m_jump_charge.reset();m_health=std::clamp(hp,0.f,max_health());m_yaw=glm::radians(yaw);m_mob.set_yaw_degrees(yaw);m_breeding=breeding;m_mob.set_scale(breeding.size_factor()*Equine::visual_scale(m_equine_kind));
    m_last_food=last;m_parent_food_a=a;m_parent_food_b=b;m_ai.set_fear(0.f);m_ai.enter_state(Horse_State::Idle);
}
