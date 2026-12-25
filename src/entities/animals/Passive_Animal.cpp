#include "physics/Surface_Drag.h"
#include "world/transport/Boat_Growth.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Physics.h"
#include "entities/animals/Passive_Animal.h"
#include "entities/effects/Environment_Damage.h"
#include "physics/Slime_Landing.h"
#include "physics/Mob_Fall_World.h"
#include "physics/Mob_Web_Contact.h"
#include "world/crafting/Hay_Bale.h"
#include "utils/logging/Logger.h"
#include <cstdlib>
#include "world/chunks/Chunk_Manager.h"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace {
    constexpr float k_hitbox_margin = 0.1f;
    std::string sheep_model(uint8_t color){
        return color==0?"assets/mobs/sheep.glb":
            "assets/mobs/sheep_fleece/"+std::to_string(color)+".glb";
    }
}

// Таблица видов. Все числа — из Config; добавить вид = добавить строку.
const Passive_Stats& passive_stats(Passive_Kind kind) {
        static const Passive_Stats cow{
            "Cow", "assets/mobs/cow.glb",
            Config::min_cow_count, Config::cow_spawn_radius_min, Config::cow_spawn_radius_max,
            Config::cow_walk_speed, Config::cow_width, Config::cow_height, Config::cow_max_health,
            Config::cow_panic_seconds, Config::cow_panic_speed, Config::cow_invulnerable_seconds,
            Config::cow_death_seconds, Config::cow_respawn_delay,
            Block_Types::Wheat, Block_Types::Raw_Beef, Config::cow_drop_min, Config::cow_drop_max,
            true,   // корова плавает
        };
        static const Passive_Stats sheep{
                "Sheep", "assets/mobs/sheep.glb",
                Config::min_sheep_count, Config::sheep_spawn_radius_min, Config::sheep_spawn_radius_max,
                Config::sheep_walk_speed, Config::sheep_width, Config::sheep_height, Config::sheep_max_health,
                Config::sheep_panic_seconds, Config::sheep_panic_speed, Config::sheep_invulnerable_seconds,
                Config::sheep_death_seconds, Config::sheep_respawn_delay,
                Block_Types::Wheat, Block_Types::White_Wool, 1, 2, // шерсть нужна для ковров и кроватей
                true,   // овца плавает
        };
    static const Passive_Stats chicken{
        "Chicken", "assets/mobs/chicken.glb", 4, 16.f, 48.f, 1.6f, .45f, .75f, 4.f,
        3.f, 3.4f, .45f, .6f, 30.f, Block_Types::Wheat_Seeds, Block_Types::Raw_Chicken, 1, 1, true
    };
    return kind == Passive_Kind::Chicken ? chicken : kind == Passive_Kind::Sheep ? sheep : cow;
}

Passive_Animal::Passive_Animal(Passive_Kind kind, std::string name, const glm::vec3& spawn_position)
    : m_kind(kind), m_name(std::move(name)), m_rng(std::random_device{}()) {
    m_health = passive_stats(kind).max_health;
    if (kind == Passive_Kind::Chicken) m_egg_timer=std::uniform_real_distribution<float>(300.f,600.f)(m_rng);
    m_mob.set_position(spawn_position);
    std::uniform_real_distribution<float> t(0.5f, 5.0f);
    m_state_timer = t(m_rng);
    std::uniform_real_distribution<float> a(0.0f, 6.2831853f);
    const float angle = a(m_rng);
    m_walk_direction = glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
    m_mob.set_yaw_degrees(glm::degrees(std::atan2(m_walk_direction.x, m_walk_direction.z)));
}

bool Passive_Animal::load_model() {
    const bool ok = m_kind==Passive_Kind::Sheep ?
        m_mob.load(sheep_model(m_fleece_color)):m_mob.load(stats().model_path);
    if(ok&&m_kind==Passive_Kind::Sheep){
        m_graze_head=m_mob.bone_index("Head");
        if(!m_has_wool)m_mob.set_hidden_material_matching("Sheep_Fur");
    }
    if (ok && m_mob.has_animation("Idle")) m_mob.play_animation("Idle");
    return ok;
}

bool Passive_Animal::dye_fleece(uint8_t palette) {
    if(!has_wool()||m_dying||palette>=Sheep_Fleece::count||palette==m_fleece_color)return false;
    // Same topology, material names and clips; only the shared fur texture
    // changes. A failed load leaves the previous model and dye slot alone.
    const bool tucked=m_mob.cart_quadruped_pose();
    const auto original=m_mob.model_asset();
    if(tucked)m_mob.set_cart_quadruped_pose(false);
    if(!m_mob.load(sheep_model(palette))||(tucked&&!m_mob.set_cart_quadruped_pose(true))){
        m_mob.use_model_asset(original);if(tucked)m_mob.set_cart_quadruped_pose(true);return false;
    }
    m_fleece_color=palette;
    return true;
}

bool Passive_Animal::shear() {
    if (m_kind != Passive_Kind::Sheep || m_dying || m_breeding.is_baby() || !m_has_wool) return false;
    // Потенциально выделяющая память операция до изменения игрового состояния.
    m_mob.set_hidden_material_matching("Sheep_Fur");
    m_has_wool = false;
    m_wool_regrow_seconds = 90.0f;
    return true;
}

void Passive_Animal::set_walking(bool walking) {
    m_walking = walking;
    if (walking) {
        std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
        const float angle = angle_dist(m_rng);
        m_walk_direction = glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
        m_wander_target = m_mob.get_position() + m_walk_direction * 7.0f;
        m_mob.set_yaw_degrees(glm::degrees(std::atan2(m_walk_direction.x, m_walk_direction.z)));
    }
    const char* animation = walking ? "Walk" : "Idle";
    if (m_mob.has_animation(animation)) m_mob.play_animation(animation);
}

bool Passive_Animal::collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const {
    constexpr float epsilon = 0.001f;
    const Passive_Stats& s = stats();
    const float half_width = s.width * 0.5f;
    const int min_x = static_cast<int>(std::floor(position.x - half_width + epsilon));
    const int max_x = static_cast<int>(std::floor(position.x + half_width - epsilon));
    const int min_y = static_cast<int>(std::floor(position.y + epsilon));
    const int max_y = static_cast<int>(std::floor(position.y + s.height - epsilon));
    const int min_z = static_cast<int>(std::floor(position.z - half_width + epsilon));
    const int max_z = static_cast<int>(std::floor(position.z + half_width - epsilon));
    for (int y = min_y; y <= max_y; ++y)
        for (int z = min_z; z <= max_z; ++z)
            for (int x = min_x; x <= max_x; ++x)
                if (Bed_Collision::solid(chunk_manager,x,y,z,position,half_width,half_width,s.height)) return true;
    return false;
}

void Passive_Animal::compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const {
    const Passive_Stats& s = stats();
    const glm::vec3& p = m_mob.get_position();
    const float half = s.width * 0.5f;
    out_min = glm::vec3(p.x - half, p.y, p.z - half);
    out_max = glm::vec3(p.x + half, p.y + s.height, p.z + half);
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

glm::vec3 Passive_Animal::get_hitbox_min() const { glm::vec3 lo, hi; compute_hitbox(lo, hi); return lo; }
glm::vec3 Passive_Animal::get_hitbox_max() const { glm::vec3 lo, hi; compute_hitbox(lo, hi); return hi; }

bool Passive_Animal::take_drowning_damage(float amount,Death_Admission admission) {
    if (m_dying || amount <= 0.0f) return false;
    amount*=m_effects.damage_factor();
    if(m_health-amount<=0.f&&!admission())return false;
    m_health -= amount;
    m_hurt_flash_timer = 0.4f;
    if (m_health <= 0.0f) {
        m_dying = true;
        m_death_timer = 0.0f;
        m_knockback = glm::vec3(0.0f);
        return true;
    }
    return false;
}

bool Passive_Animal::take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission) {
    if (m_dying || amount <= 0.0f || m_invulnerable_timer > 0.0f) return false;
    amount*=m_effects.damage_factor();
    if (m_health - amount <= 0.f && !admission()) return false;
    m_health -= amount;
    m_invulnerable_timer = stats().invulnerable_seconds;
    m_hurt_flash_timer = 0.4f;

    glm::vec3 away = m_mob.get_position() - attacker_position;
    away.y = 0.0f;
    if (glm::length(away) < 0.001f) away = glm::vec3(1.0f, 0.0f, 0.0f);
    away = glm::normalize(away);
    m_knockback = away * 5.0f;
    m_vertical_velocity = 4.0f;
    m_on_ground = false;

    if (m_health <= 0.0f) {
        m_dying = true;
        m_death_timer = 0.0f;
        m_knockback = glm::vec3(0.0f);
        return true;
    }
    m_panic_timer = stats().panic_seconds;
    m_walk_direction = away;
    m_panic_target = m_mob.get_position() + away * 12.0f;
    m_mob.set_yaw_degrees(glm::degrees(std::atan2(away.x, away.z)));
    if (m_mob.has_animation("Walk")) m_mob.play_animation("Walk");
    return false;
}

void Passive_Animal::seek_towards(const glm::vec3& target) {
    glm::vec3 d = target - m_mob.get_position();
    d.y = 0.0f;
    if (glm::length(d) < 0.05f) return;
    m_seek_dir = glm::normalize(d);
    m_seek_target = target;
    if (m_seek_timer <= 0.0f && m_mob.has_animation("Walk")) m_mob.play_animation("Walk");
    m_seek_timer = 0.3f;
    m_mob.set_yaw_degrees(glm::degrees(std::atan2(m_seek_dir.x, m_seek_dir.z)));
}

void Passive_Animal::set_bird_carried(bool carried) noexcept {
    carried=carried&&m_kind==Passive_Kind::Chicken;
    if(m_bird_carried==carried)return;
    m_bird_carried=carried;m_fall.clear();
    m_navigation_agent.reset();m_vertical_velocity=0.f;m_knockback=glm::vec3(0.f);
    m_on_ground=false;
}

void Passive_Animal::place_raid_bird(glm::vec3 feet,float yaw,bool walking){
    if(!m_bird_carried||m_dying)return;
    m_mob.set_position(feet);m_mob.set_yaw_degrees(yaw);set_walking(walking);
}

bool Passive_Animal::seat_in_boat(uint64_t id,glm::vec3 feet,float yaw,bool rail_cart)noexcept{
    if(!m_mob.set_cart_quadruped_pose(rail_cart&&m_kind!=Passive_Kind::Chicken))return false;
    if(m_boat_id!=id){
        m_navigation_agent.reset();m_knockback={};m_vertical_velocity=0.f;m_fall.clear();m_seek_timer=0.f;
        if(m_graze_plan)clear_grazing();
    }
    m_boat_id=id;m_mob.set_position(feet);m_mob.set_yaw_degrees(yaw);m_on_ground=false;return true;
}
void Passive_Animal::leave_boat(glm::vec3 feet)noexcept{
    m_mob.set_cart_quadruped_pose(false);m_boat_id=0;m_mob.set_position(feet);m_navigation_agent.reset();m_knockback={};
    m_vertical_velocity=0.f;m_fall.clear();m_on_ground=false;m_seek_timer=0.f;
}
void Passive_Animal::update(float dt, const Chunk_Manager& chunk_manager, Mob_Nav::System* nav,bool defer_motion_death) {
    m_motion_death.begin(defer_motion_death);
    const Passive_Stats& s = stats();
    const int regen_ticks = m_effects.update(dt);
    if (!m_dying && regen_ticks > 0) m_health = std::min(s.max_health, m_health + static_cast<float>(regen_ticks));
    if(const int poison=m_effects.take_poison_ticks();!m_dying&&poison>0&&m_health>1.f)m_health=std::max(1.f,m_health-float(poison));
    if (m_dying) {
        if(m_graze_plan)clear_grazing();
        m_death_timer += dt;
        const float fall_t = std::clamp(m_death_timer / (s.death_seconds * 0.75f), 0.0f, 1.0f);
        m_mob.set_roll_pivot_height(s.width * 0.5f);
        m_mob.set_roll_degrees(90.0f * fall_t * fall_t);
        m_mob.set_hurt_flash(0.8f);
        m_mob.update(dt);
        return;
    }

    if(m_bird_carried){
        m_invulnerable_timer=std::max(0.f,m_invulnerable_timer-dt);
        m_hurt_flash_timer=std::max(0.f,m_hurt_flash_timer-dt);
        m_panic_timer=std::max(0.f,m_panic_timer-dt);
        m_mob.set_hurt_flash(m_hurt_flash_timer/.4f);m_mob.update(dt);
        return;
    }
    if(m_kind==Passive_Kind::Sheep&&!m_has_wool)
        m_wool_regrow_seconds=std::max(0.f,m_wool_regrow_seconds-dt);
    m_breeding.update(dt);
    if(m_boat_id&&!Boat_Growth::model_can_expand(m_mob,s.width,s.height,m_breeding.size_factor(),chunk_manager))
        Boat_Growth::freeze_at_visible_size(m_breeding,m_mob.get_scale());
    if (m_kind == Passive_Kind::Chicken && !m_breeding.is_baby()) {
        m_egg_timer = std::max(0.f,m_egg_timer-dt); // zero persists until the egg is published
    }
    m_mob.set_scale(m_breeding.size_factor());
    m_invulnerable_timer = std::max(0.0f, m_invulnerable_timer - dt);
    m_hurt_flash_timer = std::max(0.0f, m_hurt_flash_timer - dt);
    m_mob.set_hurt_flash(m_hurt_flash_timer / 0.4f);
    if(m_boat_id){
        m_knockback={};m_vertical_velocity=0.f;m_fall.clear();m_navigation_agent.reset();
        if(m_mob.has_animation("Idle"))m_mob.play_animation("Idle");
        m_mob.update(dt);return;
    }

    const bool was_panicking = m_panic_timer > 0.0f;
    m_panic_timer = std::max(0.0f, m_panic_timer - dt);
    const bool was_seeking = m_seek_timer > 0.0f;
    m_seek_timer = std::max(0.0f, m_seek_timer - dt);
    if ((was_panicking && m_panic_timer <= 0.0f) || (was_seeking && m_seek_timer <= 0.0f)) {
        const char* animation = m_walking ? "Walk" : "Idle";
        if (m_mob.has_animation(animation)) m_mob.play_animation(animation);
    }

    // Простое «мышление»: постоять — пройтись — постоять.
    if(!m_graze_plan)m_state_timer-=dt;
    if (!m_graze_plan&&m_state_timer <= 0.0f) {
        std::uniform_real_distribution<float> idle_time(3.0f, 9.0f), walk_time(2.0f, 5.0f);
        set_walking(!m_walking);
        m_state_timer = m_walking ? walk_time(m_rng) : idle_time(m_rng);
    }

    glm::vec3 position = m_mob.get_position();
    // Вода: плавающие всплывают, остальные тонут; воздух тратится, пока голова под водой.
    const Liquid_Physics::Sample wet = Liquid_Physics::sample(chunk_manager, position, s.height);
    const auto foot_cell=glm::ivec3(glm::floor(position+glm::vec3(0,.01f,0)));
    if(wet.body_in_liquid||(!m_on_ground&&(!wet.head_resident||
       !Environment_Damage::resident_block(chunk_manager,foot_cell.x,foot_cell.y,foot_cell.z)||
       Liquid_Physics::point_in_water(chunk_manager,position+glm::vec3(0,.05f,0)))))
        m_fall.clear();
    else m_fall.observe(position.y);
    if (const int events = m_breath.tick_resident(dt, wet.head_resident, wet.head_in_liquid&&!m_effects.has(Status_Effect::Water_Breathing), Config::breath_max_seconds)) {
        m_motion_death.damage(*this,static_cast<float>(events) * Config::drown_damage);
        if(m_dying||m_motion_death.pending())return;
    }
    if (wet.body_in_liquid) {
        m_vertical_velocity = Liquid_Physics::swim_vertical_velocity(wet, s.can_swim, false, m_vertical_velocity, dt);
    } else {
        m_vertical_velocity = std::max(m_kind==Passive_Kind::Chicken?Mob_Fall::chicken_descent_limit:Config::mob_max_fall_speed,
                                       m_vertical_velocity + Config::mob_gravity * dt);
    }

    const bool panicking = m_panic_timer > 0.0f && !m_lead_goal;
    const bool grazing=m_graze_plan.has_value()&&!is_panicking();
    const bool seeking = !grazing && !panicking && (m_lead_goal?Animal_Lead::pull(position,*m_lead_goal):m_seek_timer>0.f);
    glm::vec3 velocity = m_knockback;
    bool nav_jump = false;
    const bool roaming=m_walking&&!m_lead_goal&&!grazing;
    const bool moving = panicking || seeking || roaming;
    if (moving && nav) {
        glm::vec3 goal = panicking ? m_panic_target : (seeking ? m_lead_goal.value_or(m_seek_target) : m_wander_target);
        if (panicking && glm::length(glm::vec2(goal.x-position.x,goal.z-position.z)) < 2.5f) {
            m_panic_target = position + m_walk_direction * 10.0f;
            goal = m_panic_target;
        }
        const auto steer = m_navigation_agent.steer(*nav,chunk_manager,dt,position,goal,
                                                     s.width,s.height,Mob_Nav::Travel::Ground,
                                                     panicking ? 0 : (seeking ? 2 : 4));
        nav_jump = steer.jump;
        const float speed = panicking ? s.panic_speed : (seeking ? s.walk_speed*1.8f : s.walk_speed);
        velocity += steer.direction * speed;
        if (glm::length(steer.direction)>0.05f)
            m_mob.set_yaw_degrees(glm::degrees(std::atan2(steer.direction.x,steer.direction.z)));
    } else {
        m_navigation_agent.reset();
        if (panicking) velocity += m_walk_direction * s.panic_speed;
        else if (seeking) velocity += m_seek_dir * s.walk_speed * 1.8f;
        else if (roaming) velocity += m_walk_direction * s.walk_speed;
    }
    m_knockback *= std::exp(-6.0f * dt);
    if (glm::length(m_knockback) < 0.05f) m_knockback = glm::vec3(0.0f);

    // В воде замедляется и сносится течением.
    velocity = velocity * Liquid_Physics::horizontal_drag(wet) * m_effects.speed_factor() * Surface_Drag::moving(chunk_manager,position,m_on_ground,velocity) + wet.flow;
    velocity*=Mob_Web_Contact::horizontal_factor(chunk_manager,position,s.height);

    bool blocked = false;
    glm::vec3 target = position;
    target.x += velocity.x * dt;
    if (!collides_at(target, chunk_manager)) position.x = target.x;
    else if (std::abs(velocity.x) > 0.01f) blocked = true;
    target = position;
    target.z += velocity.z * dt;
    if (!collides_at(target, chunk_manager)) position.z = target.z;
    else if (std::abs(velocity.z) > 0.01f) blocked = true;

    if ((blocked || nav_jump) && m_on_ground) {
        if (moving) { m_vertical_velocity = 7.0f*m_effects.jump_factor(); m_on_ground = false; }
        if (m_walking && !panicking && !seeking) { m_state_timer = 0.0f; } // упёрлась — выбирает новое направление
    }

    target = position;
    target.y += Mob_Web_Contact::vertical_delta(chunk_manager,position,s.height,dt,m_vertical_velocity,m_fall);
    std::optional<Mob_Fall::Contact> landing;
    if(!m_on_ground&&m_vertical_velocity<0.f){
        landing=Mob_Fall::world_contact(chunk_manager,position,target.y,s.width*.5f,
            [&](float y){return Mob_Fall::clear_body(chunk_manager,{position.x,y,position.z},s.width*.5f,s.height);});
    }
    if(landing){
        position.y=landing->surface+Mob_Fall::epsilon;
        m_mob.set_position(position);
        // Explicit smoke-test trace of committed physical contact, not a sampled pose.
        static const bool trace_contact=std::getenv("OPTICRAFT_CMDFILE")&&
            std::getenv("OPTICRAFT_SHALLOW_SURFACE_SMOKE");
        if(trace_contact&&!custom_name.empty())
            LOG_INFO("[Shallow Contact] "+custom_name+" feet="+std::to_string(position.y));
        const bool immersed=wet.body_in_liquid||Liquid_Physics::point_in_water(chunk_manager,position+glm::vec3(0,.05f,0))||
            Liquid_Physics::sample(chunk_manager,position,s.height).body_in_liquid;
        const float before=m_vertical_velocity;
        const float distance=m_fall.peak?*m_fall.peak-landing->surface:0.f;
        Mob_Fall::record_farmland(m_fall,chunk_manager,*landing,position,!is_baby()&&m_kind!=Passive_Kind::Chicken,immersed);
        const int amount=(immersed||m_kind==Passive_Kind::Chicken)?(m_fall.clear(),0):m_fall.land(landing->surface,landing->support);
        if(m_kind==Passive_Kind::Chicken&&distance>3.f&&std::getenv("OPTICRAFT_CMDFILE"))
            LOG_INFO("[Chicken landing] speed="+std::to_string(before)+" distance="+std::to_string(distance));
        const float rebound=immersed?0.f:Mob_Fall::rebound(landing->support,before);
        m_vertical_velocity=rebound;m_on_ground=rebound<=0.f;
        if(amount>0){m_motion_death.damage(*this,float(amount));if(m_dying||m_motion_death.pending())return;}
    }else if (collides_at(target, chunk_manager)) {
        if (m_vertical_velocity < 0.0f){m_on_ground = true;m_fall.clear();}
        m_vertical_velocity = 0.0f;
    } else {
        position.y = target.y;
        m_on_ground = false;
        if(Liquid_Physics::point_in_water(chunk_manager,position+glm::vec3(0,.05f,0))||
           Liquid_Physics::sample(chunk_manager,position,s.height).body_in_liquid)m_fall.clear();
        else m_fall.observe(position.y);
    }

    m_mob.set_position(position);
    m_mob.update(dt);
}

void Passive_Animal::grazing_pose(float amount) noexcept {
    // Sheep rigs look along local +Z. Positive local X tilts the muzzle down.
    m_mob.set_pose_offset(0,m_graze_head,glm::angleAxis(.72f*amount,glm::vec3(1,0,0)));
}

void Passive_Animal::clear_grazing() noexcept {
    m_graze_plan.reset();
    m_graze_bitten=false;
    m_graze_remaining=0.f;
    m_graze_retry=Sheep_Grazing::retry_seconds;
    m_state_timer=0.f;
    grazing_pose(0.f);
}

bool Passive_Animal::tick_grazing(float dt,Chunk_Manager& chunks,bool alter_terrain) {
    namespace G=Sheep_Grazing;
    if(m_kind!=Passive_Kind::Sheep||dt<=0.f||!std::isfinite(dt))return false;
    if(m_dying||!m_on_ground||is_panicking()||(m_lead_goal&&Animal_Lead::pull(get_position(),*m_lead_goal))){
        if(m_graze_plan)clear_grazing();
        return false;
    }
    const auto current=[&] {
        // Lift only a tiny epsilon to treat ground contact at exact voxel
        // boundaries consistently. The physics phase requires solid support.
        const auto feet=glm::ivec3(glm::floor(get_position()+glm::vec3(0,.03125f,0)));
        return G::plan(feet,[&](glm::ivec3 p){
            return Environment_Damage::resident_block(chunks,p.x,p.y,p.z);
        });
    };
    if(!m_graze_plan){
        if(!m_has_wool&&m_wool_regrow_seconds>0.f)return false;
        m_graze_retry=std::max(0.f,m_graze_retry-dt);
        if(m_graze_retry>0.f)return false;
        if(m_has_wool){
            m_graze_retry=G::retry_seconds;
            const float chance=m_breeding.is_baby()?G::lamb_opportunity:G::adult_opportunity;
            if(std::uniform_real_distribution<float>(0.f,1.f)(m_rng)>=chance)return false;
        }
        m_graze_plan=current();
        if(!m_graze_plan){m_graze_retry=G::retry_seconds;return false;}
        m_graze_remaining=G::duration;
        if(m_mob.has_animation("Idle"))m_mob.play_animation("Idle");
        return false;
    }
    m_graze_remaining-=dt;
    bool ate=false;
    if(!m_graze_bitten&&m_graze_remaining<=G::bite_remaining){
        const auto live=current();
        if(live!=m_graze_plan||(alter_terrain&&!chunks.set_plant_block_world(live->cell,live->to))){
            clear_grazing();return false;
        }
        m_graze_bitten=true;
        m_has_wool=true;
        m_wool_regrow_seconds=0.f;
        m_mob.clear_hidden_material();
        // Only a successful, still-valid bite accelerates growth.
        if(m_breeding.is_baby())m_breeding.grow_left=G::growth_after_bite(m_breeding.grow_left);
        ate=true;
    }
    if(m_graze_remaining<=0.f)clear_grazing();
    else {
        const float dip=std::clamp(std::min((G::duration-m_graze_remaining)/.28f,m_graze_remaining/.34f),0.f,1.f);
        grazing_pose(dip*dip*(3.f-2.f*dip));
    }
    return ate;
}

void Passive_Animal::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const {
    m_mob.render(shader, view, projection, ambient_intensity);
}

void Passive_Animal::on_nearby_threat(const glm::vec3& attacker, bool witnessed_kill) {
    if (m_dying) return;
    const glm::vec3 to = glm::vec3(m_mob.get_position().x - attacker.x, 0.0f, m_mob.get_position().z - attacker.z);
    if (glm::dot(to, to) < 0.001f) return;
    m_walk_direction = glm::normalize(to);
    m_panic_target = m_mob.get_position() + m_walk_direction * (witnessed_kill ? 16.0f : 10.0f);
    m_panic_timer = std::max(m_panic_timer, witnessed_kill ? stats().panic_seconds * 1.8f : 1.4f);
    m_seek_timer = 0.0f;
    m_mob.set_yaw_degrees(glm::degrees(std::atan2(m_walk_direction.x, m_walk_direction.z)));
    if (m_mob.has_animation("Walk")) m_mob.play_animation("Walk");
}
