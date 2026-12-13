#include "core/game/Tick.h"
#include "entities/hostile/Hostile_Extras.h"
//
// Created by noktemor on 15.10.2026.
//
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Physics.h"
#include "utils/configs/Config_Player.h"
#include "entities/hostile/Hostile_Mob.h"
#include "world/chunks/Chunk_Manager.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace {
    constexpr float k_hitbox_margin = 0.1f;
}

const Hostile_Stats& hostile_stats(Hostile_Kind kind,unsigned tier) {
    static const Hostile_Stats zombie{
        "Zombie", "assets/mobs/zombie.glb",
        Config::min_zombie_count, Config::zombie_spawn_radius_min, Config::zombie_spawn_radius_max,
        Config::zombie_walk_speed, Config::zombie_run_speed, Config::zombie_detect_range,
        Config::zombie_width, Config::zombie_height, Config::zombie_max_health,
        Config::zombie_attack_damage, Config::zombie_attack_reach, Config::zombie_attack_cooldown,
        Config::zombie_invulnerable_seconds, Config::zombie_death_seconds,
        false,   // зомби не плавает — тонет
    };
    static const Hostile_Stats skeleton{
        "Skeleton", "assets/mobs/skeleton.glb",
        Config::min_skeleton_count, Config::skeleton_spawn_radius_min, Config::skeleton_spawn_radius_max,
        Config::skeleton_walk_speed, Config::skeleton_run_speed, Config::skeleton_detect_range,
        Config::skeleton_width, Config::skeleton_height, Config::skeleton_max_health,
        Config::skeleton_attack_damage, 16.f, Config::skeleton_attack_cooldown,
        Config::skeleton_invulnerable_seconds, Config::skeleton_death_seconds,
        false,   // скелет не плавает — тонет
    };
    static const Hostile_Stats spider{
        "Spider", "assets/mobs/spider.glb",
        Config::min_spider_count, Config::spider_spawn_radius_min, Config::spider_spawn_radius_max,
        Config::spider_walk_speed, Config::spider_run_speed, Config::spider_detect_range,
        Config::spider_width, Config::spider_height, Config::spider_max_health,
        Config::spider_attack_damage, Config::spider_attack_reach, Config::spider_attack_cooldown,
        Config::spider_invulnerable_seconds, Config::spider_death_seconds,
        false,   // паук не плавает — тонет
    };
    static const Hostile_Stats spore_crawler{"Spore Crawler","assets/mobs/spore_crawler.glb",2,16,50,.9f,2.15f,18,1.8f,1.30f,20,0,2.5f,1,.4f,.8f,false};
    static const Hostile_Stats rift_scarab{"Rift Scarab","assets/mobs/rift_scarab.glb",1,16,50,1.25f,3.2f,24,1.7f,1.15f,32,6,2.2f,1,.4f,.8f,false};
    static const Hostile_Stats witch{"Witch","assets/mobs/witch.glb",1,16,50,1.0f,2.0f,18,.65f,1.95f,26,3,8.f,2.5f,.4f,.8f,false};
    static const Hostile_Stats slime{"Slime","assets/mobs/slime.glb",2,16,50,.8f,2.1f,12,.9f,.9f,12,3,1.35f,1,.4f,.6f,true};
    static const Hostile_Stats dusk_harrow{"Dusk Harrow","assets/mobs/dusk_harrow.glb",1,18,56,1.4f,3.35f,20,1.05f,1.55f,28,5,1.55f,1.15f,.4f,.85f,false};
    // Original Nether fauna. Five habitats and five distinguishable combat profiles.
    static const Hostile_Stats emberback{"Emberback","assets/mobs/nether_emberback.glb",2,18,52,.72f,1.75f,17,1.45f,1.65f,42,7,1.85f,1.55f,.40f,1.0f,false};
    static const Hostile_Stats bloodroot_fang{"Bloodroot Fang","assets/mobs/nether_bloodroot_fang.glb",2,18,52,1.2f,3.2f,15,1.25f,1.38f,28,5,1.75f,.95f,.40f,.8f,false};
    static const Hostile_Stats azure_phantom{"Azure Phantom","assets/mobs/nether_azure_phantom.glb",1,18,54,1.45f,3.0f,21,.95f,1.85f,24,4,1.65f,.9f,.40f,.8f,false};
    static const Hostile_Stats echo_wailer{"Echo Wailer","assets/mobs/nether_echo_wailer.glb",2,18,55,1.0f,2.3f,25,.72f,1.92f,22,3,15.5f,2.35f,.40f,.8f,false};
    static const Hostile_Stats basalt_hopper{"Basalt Hopper","assets/mobs/nether_basalt_hopper.glb",2,18,52,.9f,3.4f,19,1.25f,1.25f,30,6,1.7f,1.1f,.40f,.85f,false};
    static const auto medium=[] {auto s=slime;s.width*=.68f;s.height*=.68f;s.max_health=6;s.attack_damage=2;s.attack_reach=.95f;return s;}();
    static const auto small=[] {auto s=slime;s.width*=.42f;s.height*=.42f;s.max_health=3;s.attack_damage=1;s.attack_reach=.65f;return s;}();
    switch (kind) {
        case Hostile_Kind::SporeCrawler:return spore_crawler;
        case Hostile_Kind::RiftScarab:return rift_scarab;
        case Hostile_Kind::Witch:return witch;
        case Hostile_Kind::DuskHarrow:return dusk_harrow;
        case Hostile_Kind::Emberback:return emberback;
        case Hostile_Kind::BloodrootFang:return bloodroot_fang;
        case Hostile_Kind::AzurePhantom:return azure_phantom;
        case Hostile_Kind::EchoWailer:return echo_wailer;
        case Hostile_Kind::BasaltHopper:return basalt_hopper;
        case Hostile_Kind::Slime:return tier==0?small:tier==1?medium:slime;
        case Hostile_Kind::Skeleton: return skeleton;
        case Hostile_Kind::Spider: return spider;
        default: return zombie;
    }
}

Hostile_Mob::Hostile_Mob(Hostile_Kind kind, std::string name, const glm::vec3& spawn_position,unsigned tier, bool roll_equipment)
    : m_kind(kind), m_slime_tier(std::min(tier,2u)), m_name(std::move(name)), m_rng(std::random_device{}()) {
    m_health = stats().max_health;
    m_mob.set_position(spawn_position);
    std::uniform_real_distribution<float> t(0.5f, 4.0f);
    m_state_timer = t(m_rng);
    std::uniform_real_distribution<float> a(0.0f, 6.2831853f);
    const float angle = a(m_rng);
    m_walk_direction = glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
    m_mob.set_anthropomorphic(m_kind==Hostile_Kind::Zombie||m_kind==Hostile_Kind::Skeleton||m_kind==Hostile_Kind::Witch);
    if (roll_equipment) roll_spawn_equipment();
}

bool Hostile_Mob::load_model() {
    const bool ok = m_mob.load(stats().model_path);
    if(m_kind==Hostile_Kind::Slime)m_mob.set_scale(Hostile_Extras::slime_scale(m_slime_tier));
    if (ok && m_mob.has_animation("Idle")) m_mob.play_animation("Idle");
    return ok;
}

namespace {
Block_Types hostile_armor_choice(std::mt19937& rng, Mob_Equipment_Slot slot) {
    const auto pick=[&](const auto& pool){
        std::uniform_int_distribution<std::size_t> pick_index(0, pool.size()-1);
        return pool[pick_index(rng)];
    };
    std::uniform_real_distribution<float> quality(0.0f, 1.0f);
    const float q = quality(rng);
    switch (slot) {
        case Mob_Equipment_Slot::Helmet:
            if (q < 0.45f) return Block_Types::Leather_Helmet;
            if (q < 0.70f) return Block_Types::Gold_Helmet;
            if (q < 0.93f) return Block_Types::Iron_Helmet;
            return Block_Types::Diamond_Helmet;
        case Mob_Equipment_Slot::Chestplate:
            if (q < 0.45f) return Block_Types::Leather_Chestplate;
            if (q < 0.70f) return Block_Types::Gold_Chestplate;
            if (q < 0.93f) return Block_Types::Iron_Chestplate;
            return Block_Types::Diamond_Chestplate;
        case Mob_Equipment_Slot::Leggings:
            if (q < 0.45f) return Block_Types::Leather_Leggings;
            if (q < 0.70f) return Block_Types::Gold_Leggings;
            if (q < 0.93f) return Block_Types::Iron_Leggings;
            return Block_Types::Diamond_Leggings;
        case Mob_Equipment_Slot::Boots:
            if (q < 0.45f) return Block_Types::Leather_Boots;
            if (q < 0.70f) return Block_Types::Gold_Boots;
            if (q < 0.93f) return Block_Types::Iron_Boots;
            return Block_Types::Diamond_Boots;
        default: return Block_Types::Air;
    }
}
}

bool Hostile_Mob::burns_in_daylight() const {
    return m_kind == Hostile_Kind::Zombie || m_kind == Hostile_Kind::Skeleton;
}

bool Hostile_Mob::has_sun_protection() const {
    const Mob_Equipment* eq = m_mob.equipment();
    return eq && !eq->get(Mob_Equipment_Slot::Helmet).is_empty();
}

int Hostile_Mob::armor_points() const {
    const Mob_Equipment* eq = m_mob.equipment();
    if (!eq) return 0;
    int points = 0;
    for (Mob_Equipment_Slot slot : {Mob_Equipment_Slot::Helmet, Mob_Equipment_Slot::Chestplate,
                                    Mob_Equipment_Slot::Leggings, Mob_Equipment_Slot::Boots}) {
        const Item_Stack& item = eq->get(slot);
        if (item.is_empty()) continue;
        points += std::max(0, get_block_props(item.type).armor_points);
    }
    return points;
}

void Hostile_Mob::roll_spawn_equipment() {
    if (!(m_kind == Hostile_Kind::Zombie || m_kind == Hostile_Kind::Skeleton)) return;
    std::uniform_real_distribution<float> chance(0.0f, 1.0f);
    const float helmet_chance = m_kind == Hostile_Kind::Skeleton ? 0.24f : 0.18f;
    const float chest_chance = 0.12f;
    const float legs_chance = 0.10f;
    const float boots_chance = 0.08f;
    for (const auto [slot, threshold] : std::array<std::pair<Mob_Equipment_Slot, float>, 4>{
             std::pair{Mob_Equipment_Slot::Helmet, helmet_chance},
             std::pair{Mob_Equipment_Slot::Chestplate, chest_chance},
             std::pair{Mob_Equipment_Slot::Leggings, legs_chance},
             std::pair{Mob_Equipment_Slot::Boots, boots_chance}}) {
        if (chance(m_rng) <= threshold) {
            m_mob.equip(slot, Item_Stack{hostile_armor_choice(m_rng, slot), 1});
        }
    }
}

void Hostile_Mob::play_clip(const char* name, bool loop) {
    if (m_mob.has_animation(name)) m_mob.play_animation(name, loop);
}

void Hostile_Mob::set_walking(bool walking) {
    m_walking = walking;
    if (walking) {
        std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f);
        const float angle = angle_dist(m_rng);
        m_walk_direction = glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
        m_wander_target = m_mob.get_position() + m_walk_direction * 7.0f;
        m_mob.set_yaw_degrees(glm::degrees(std::atan2(m_walk_direction.x, m_walk_direction.z)));
    }
    play_clip(walking ? "Walk" : "Idle");
}

void Hostile_Mob::alert(const glm::vec3& player_position) {
    if (m_dying) return;
    m_memory_timer = Config::hostile_memory_seconds;
    m_target_position = player_position;
}

bool Hostile_Mob::collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const {
    constexpr float epsilon = 0.001f;
    const Hostile_Stats& s = stats();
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
                {const auto c=chunk_manager.get_chunk_coords_for_world(x,y,z);
                 if(!chunk_manager.is_chunk_loaded(c.x,c.y,c.z)||get_block_props(chunk_manager.get_block_world(x,y,z)).is_solid)return true;}
    return false;
}

void Hostile_Mob::compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const {
    const Hostile_Stats& s = stats();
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

glm::vec3 Hostile_Mob::get_hitbox_min() const { glm::vec3 lo, hi; compute_hitbox(lo, hi); return lo; }
glm::vec3 Hostile_Mob::get_hitbox_max() const { glm::vec3 lo, hi; compute_hitbox(lo, hi); return hi; }

bool Hostile_Mob::take_drowning_damage(float amount,Death_Admission admission) {
    if (m_dying || amount <= 0.0f) return false;
    amount*=m_effects.damage_factor();
    if(m_health-amount<=0.f&&!admission())return false;
    m_health-=amount;
    m_hurt_flash_timer = 0.4f;
    if (m_health <= 0.0f) {
        m_split_pending=m_kind==Hostile_Kind::Slime&&m_slime_tier>0;
        m_dying = true;
        m_death_timer = 0.0f;
        m_knockback = glm::vec3(0.0f);
        return true;
    }
    return false;
}

bool Hostile_Mob::take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission) {
    if (m_dying || amount <= 0.0f || m_invulnerable_timer > 0.0f) return false;
    amount*=m_effects.damage_factor();
    // Thick volcanic plates mitigate ordinary impacts and make the species
    // distinct from fast fragile Nether hunters without inventing equipment.
    if(m_kind==Hostile_Kind::Emberback)amount*=0.74f;
    const int armor = armor_points();
    if (armor > 0) amount *= std::max(0.20f, 1.0f - 0.04f * static_cast<float>(armor));
    if (m_health - amount <= 0.f && !admission()) return false;
    m_health -= amount;
    m_invulnerable_timer = stats().invulnerable_seconds;
    m_hurt_flash_timer = 0.4f;

    glm::vec3 away = m_mob.get_position() - attacker_position;
    away.y = 0.0f;
    if (glm::length(away) < 0.001f) away = glm::vec3(1.0f, 0.0f, 0.0f);
    away = glm::normalize(away);
    const float impulse=m_kind==Hostile_Kind::Emberback?1.0f:3.0f;
    m_knockback = away * impulse;
    m_vertical_velocity = m_kind==Hostile_Kind::Emberback?1.7f:4.0f;
    m_on_ground = false;

    if (m_health <= 0.0f) {
        m_split_pending=m_kind==Hostile_Kind::Slime&&m_slime_tier>0;
        m_dying = true;
        m_death_timer = 0.0f;
        m_knockback = glm::vec3(0.0f);
        return true;
    }
    // Ударили — враг злится и бежит за обидчиком.
    m_windup.cancel();
    alert(attacker_position);
    if(m_kind==Hostile_Kind::RiftScarab||m_kind==Hostile_Kind::AzurePhantom)m_teleport_requested=true;
    return false;
}

Hostile_Result Hostile_Mob::update(float dt, const Chunk_Manager& chunk_manager, const Hostile_Context& context, Mob_Nav::System* nav,
                                   Death_Admission environmental_admission) {
    const Hostile_Stats& s = stats();
    const int regen_ticks = m_effects.update(dt);
    if (!m_dying && regen_ticks > 0) m_health = std::min(s.max_health, m_health + static_cast<float>(regen_ticks));
    if(const int poison=m_effects.take_poison_ticks();!m_dying&&poison>0&&m_health>1.f)m_health=std::max(1.f,m_health-float(poison));
    if (m_dying) {
        m_death_timer += dt;
        const float fall_t = std::clamp(m_death_timer / (s.death_seconds * 0.75f), 0.0f, 1.0f);
        m_mob.set_roll_pivot_height(s.width * 0.5f);
        m_mob.set_roll_degrees(90.0f * fall_t * fall_t);
        m_mob.set_hurt_flash(0.8f);
        m_mob.update(dt);
        return {};
    }

    m_invulnerable_timer = std::max(0.0f, m_invulnerable_timer - dt);
    m_hurt_flash_timer = std::max(0.0f, m_hurt_flash_timer - dt);
    m_mob.set_hurt_flash(m_hurt_flash_timer / 0.4f);
    if (m_attack_cooldown > 0) --m_attack_cooldown;

    // --- Память о преследовании --------------------------------------------------------
    // Игрок — цель, только если жив и враг может его трогать (паук — только ночью).
    const bool player_ok = context.player_alive && context.player_targetable;
    if (!player_ok) {
        m_memory_timer = 0.0f;
    } else if (context.player_seen) {
        m_memory_timer = Config::hostile_memory_seconds;
        m_target_position = context.player_position;
    } else {
        m_memory_timer = std::max(0.0f, m_memory_timer - dt);
    }

    glm::vec3 position = m_mob.get_position();
    bool teleported=false;
    if(m_teleport_requested){m_teleport_requested=false;
        std::uniform_int_distribution<int> offset(-6,6);
        for(int k=0;k<6&&!teleported;++k){auto p=position+glm::vec3(offset(m_rng),0,offset(m_rng));
            p.y=std::floor(p.y+.05f);
            for(int y:{0,1,-1}){auto q=p+glm::vec3(0,y,0);const auto f=glm::ivec3(glm::floor(q-glm::vec3(0,.05f,0)));auto c=chunk_manager.get_chunk_coords_for_world(f.x,f.y,f.z);
                if(!chunk_manager.is_chunk_loaded(c.x,c.y,c.z)||!get_block_props(chunk_manager.get_block_world(f.x,f.y,f.z)).is_solid||collides_at(q,chunk_manager))continue;
                if(Liquid_Physics::sample(chunk_manager,q,s.height).body_in_liquid)continue;
                position=q; m_mob.set_position(q);m_knockback=glm::vec3(0);m_vertical_velocity=0;m_navigation_agent.reset();teleported=true;break;}
        }
    }
    // Вода: зомби и скелет тонут (can_swim = false), воздух тратится, пока голова под водой.
    const Liquid_Physics::Sample wet = Liquid_Physics::sample(chunk_manager, position, s.height);
    if (burns_in_daylight()) {
        const glm::ivec3 head_pos = glm::ivec3(glm::floor(position + glm::vec3(0.0f, s.height * 0.92f, 0.0f)));
        const uint8_t packed_light = chunk_manager.get_packed_light_world(head_pos.x, head_pos.y, head_pos.z);
        const float sky_light = static_cast<float>((packed_light >> 4) & 0x0F);
        const bool sun_exposed = context.allow_daylight_burning && !has_sun_protection() &&
            !wet.body_in_liquid && !wet.head_in_liquid && sky_light * std::clamp(context.daylight_strength, 0.0f, 1.0f) >= 12.0f;
        if (sun_exposed) {
            m_daylight_burn_progress += dt;
            while (m_daylight_burn_progress >= 1.0f) {
                m_daylight_burn_progress -= 1.0f;
                take_drowning_damage(1.0f,environmental_admission);
                m_hurt_flash_timer = 0.4f;
                if (m_dying) { m_windup.cancel(); return {}; }
            }
        } else {
            m_daylight_burn_progress = 0.0f;
        }
    }
    if (const int events = m_breath.tick_resident(dt, wet.head_resident, wet.head_in_liquid&&!m_effects.has(Status_Effect::Water_Breathing), Config::breath_max_seconds)) {
        take_drowning_damage(static_cast<float>(events) * Config::drown_damage,environmental_admission);
        if(m_dying) {m_windup.cancel();return {}; }
    }
    if (wet.body_in_liquid) {
        m_vertical_velocity = Liquid_Physics::swim_vertical_velocity(wet, s.can_swim, false, m_vertical_velocity, dt);
    } else {
        m_vertical_velocity = std::max(Config::mob_max_fall_speed, m_vertical_velocity + Config::mob_gravity * dt);
    }
    m_knockback *= std::exp(-6.0f * dt);
    if (glm::length(m_knockback) < 0.05f) m_knockback = glm::vec3(0.0f);

    glm::vec3 horizontal{0.0f};   // желаемая скорость по XZ
    int damage = 0;
    Hostile_Result out;out.teleport=teleported;
    bool charging=false;
    if(m_kind==Hostile_Kind::SporeCrawler){const auto d=context.player_position-position;const float d2=glm::dot(d,d);
        const bool visible=player_ok&&context.player_seen;
        auto step=m_fuse.tick(visible&&d2<=2.5f*2.5f,visible&&d2<=3.5f*3.5f);
        charging=step!=Hostile_Rules::Fuse::Step::Idle;out.spore_charge=step==Hostile_Rules::Fuse::Step::Started;out.explode=step==Hostile_Rules::Fuse::Step::Detonate;
        if(charging)m_mob.set_hurt_flash(float(m_fuse.ticks%8)/8.f);
    }
    bool nav_jump = false;
    // A readable tell, followed by a fresh range/visibility check. No damage from memory.
    const auto ready_to_hit=[&](bool prey, bool valid) {
        const auto step=m_windup.advance(prey?context.prey_token:1u,valid,m_attack_cooldown,
            Tick::cooldown_ticks(m_kind==Hostile_Kind::Spider?.20f:.35f));
        if(step==Mob_Combat::Windup::Step::Started) play_clip("Attack",false);
        if(step==Mob_Combat::Windup::Step::Hit) {
            m_attack_cooldown=std::max(1u,Tick::cooldown_ticks(s.attack_cooldown));
            return true;
        }
        return false;
    };

    if(charging){m_windup.cancel();play_clip("Idle");}
    else if (context.prey_valid) {
        // --- Охота на лошадь (пауки): идут за ней круглые сутки, игрока при этом не трогают -
        glm::vec3 to_prey = context.prey_position - position;
        to_prey.y = 0.0f;
        const float prey_dist = glm::length(to_prey);
        const glm::vec3 prey_dir = prey_dist > 0.001f ? to_prey / prey_dist : glm::vec3(0.0f);
        if (prey_dir != glm::vec3(0.0f)) {
            m_mob.set_yaw_degrees(glm::degrees(std::atan2(prey_dir.x, prey_dir.z)));
        }
        const glm::vec3 closest = glm::clamp(position + glm::vec3(0.0f, s.height * 0.5f, 0.0f),
                                             context.prey_min, context.prey_max);
        const float gap = glm::length(glm::vec2(closest.x - position.x, closest.z - position.z));
        const bool prey_reachable=gap<=s.attack_reach && std::abs(closest.y-(position.y+s.height*.5f))<=Config::hostile_attack_height_tolerance && context.prey_seen;
        if (prey_reachable) {
            if (ready_to_hit(true,true)) {
                out.hit_horse = true;
                out.horse_damage = s.attack_damage;
            } else if (!m_windup.remaining && !(m_mob.has_animation("Attack") && !m_mob.is_animation_finished())) {
                play_clip("Idle");
            }
        } else {
            m_windup.cancel();
            if (nav) {
                const auto steer=m_navigation_agent.steer(*nav,chunk_manager,dt,position,
                                                           context.prey_position,s.width,s.height,Mob_Nav::Travel::Ground,0);
                horizontal=steer.direction*s.run_speed;
                nav_jump=steer.jump;
            } else horizontal=prey_dir*s.run_speed;
            play_clip("Walk");
        }
    } else if (m_memory_timer > 0.0f) {
        // --- Погоня -----------------------------------------------------------------------
        glm::vec3 to_target = m_target_position - position;
        to_target.y = 0.0f;
        const float dist = glm::length(to_target);
        const glm::vec3 dir = dist > 0.001f ? to_target / dist : glm::vec3(0.0f);
        if (dir != glm::vec3(0.0f)) {
            m_mob.set_yaw_degrees(glm::degrees(std::atan2(dir.x, dir.z)));
        }

        const bool vertical_ok = std::abs(m_target_position.y - position.y) <= Config::hostile_attack_height_tolerance;
        if (m_kind!=Hostile_Kind::SporeCrawler && dist <= s.attack_reach && (vertical_ok||((m_kind==Hostile_Kind::Witch||m_kind==Hostile_Kind::Skeleton||m_kind==Hostile_Kind::EchoWailer)&&std::abs(m_target_position.y-position.y)<4.f)) && context.player_seen && player_ok) {
            // В упор: стоим и бьём по кулдауну.
            if (ready_to_hit(false,true)) {
                // Быстрый игрок получает больший удар: бонус от скорости сверх ходьбы, без потолка.
                const float over_walk = std::max(0.0f, context.player_speed - Config::player_move_speed);
                damage = static_cast<int>(std::ceil(s.attack_damage *
                    (1.0f + over_walk * Config::mob_speed_bonus_per_speed)));
                if(m_kind==Hostile_Kind::Witch||m_kind==Hostile_Kind::Skeleton||m_kind==Hostile_Kind::EchoWailer){damage=0;out.throw_potion=true;}
            } else if (!m_windup.remaining && !(m_mob.has_animation("Attack") && !m_mob.is_animation_finished())) {
                // Замах доигран (или клипа Attack нет) — стоим на месте.
                play_clip("Idle");
            }
        } else {
            m_windup.cancel();
            // Бежим к игроку (или к последней точке, где его видели).
            if (!context.player_seen && dist < 0.8f) {
                // Пришли к последней известной точке, а игрока нет — теряем след.
                m_memory_timer = 0.0f;
            } else {
                // Asynchronous A* route from an immutable world snapshot.
                // The old random-strafe detour is only a fallback if navigation is unavailable.
                if (nav) {
                    const auto steer=m_navigation_agent.steer(*nav,chunk_manager,dt,position,
                                                               m_target_position,s.width,s.height,Mob_Nav::Travel::Ground,0);
                    horizontal=steer.direction*s.run_speed;
                    nav_jump=steer.jump;
                    if (glm::length(steer.direction)>0.05f)
                        m_mob.set_yaw_degrees(glm::degrees(std::atan2(steer.direction.x,steer.direction.z)));
                } else {
                    horizontal=dir*s.run_speed;
                }
                play_clip("Walk");
            }
        }
    } else {
        m_windup.cancel();
        // --- Блуждание -------------------------------------------------------------------
        m_state_timer -= dt;
        if (m_state_timer <= 0.0f) {
            std::uniform_real_distribution<float> idle_time(3.0f, 8.0f), walk_time(2.0f, 4.0f);
            set_walking(!m_walking);
            m_state_timer = m_walking ? walk_time(m_rng) : idle_time(m_rng);
        }
        if (m_walking) {
            if (nav) {
                const auto steer=m_navigation_agent.steer(*nav,chunk_manager,dt,position,
                                                           m_wander_target,s.width,s.height,Mob_Nav::Travel::Ground,4);
                horizontal=steer.direction*s.walk_speed;
                nav_jump=steer.jump;
                if (glm::length(steer.direction)>0.05f)
                    m_mob.set_yaw_degrees(glm::degrees(std::atan2(steer.direction.x,steer.direction.z)));
            } else horizontal=m_walk_direction*s.walk_speed;
        } else m_navigation_agent.reset();
    }

    if(m_kind==Hostile_Kind::DuskHarrow || m_kind==Hostile_Kind::BasaltHopper){
        if(m_hop_cooldown)--m_hop_cooldown;
        // Короткий читаемый прыжок выполняется только с земли и при прямой видимости цели.
        const auto d=context.player_position-position;const float d2=d.x*d.x+d.z*d.z;
        if(context.player_seen&&context.player_targetable&&m_on_ground&&m_memory_timer>0&&
           d2>9.f&&d2<70.f&&!m_hop_cooldown){
            m_vertical_velocity=7.f*m_effects.jump_factor();m_on_ground=false;
            m_hop_cooldown=70;out.hop=true;
            play_clip("Run");
        }
    }
    if(m_kind==Hostile_Kind::Slime){if(m_hop_cooldown)--m_hop_cooldown;
        if(m_on_ground&&glm::dot(horizontal,horizontal)>.01f){if(!m_hop_cooldown){m_vertical_velocity=5.2f*m_effects.jump_factor();m_on_ground=false;m_hop_cooldown=16;out.hop=true;}else horizontal=glm::vec3(0);}}
    // Soft crowd steering from immutable pre-update positions, not pairwise physics.
    if(!m_windup.remaining && damage==0 && !out.hit_horse && glm::dot(horizontal,horizontal)>.01f)
        horizontal+=context.separation*(s.run_speed*.38f);
    horizontal += m_knockback;
    // В воде замедляется и сносится течением.
    horizontal = horizontal * Liquid_Physics::horizontal_drag(wet) * m_effects.speed_factor() + wet.flow;

    // --- Физика: как у пассивных животных, с перепрыгиванием уступа при погоне -----------
    bool blocked = false;
    glm::vec3 target = position;
    target.x += horizontal.x * dt;
    if (!collides_at(target, chunk_manager)) position.x = target.x;
    else if (std::abs(horizontal.x) > 0.01f) blocked = true;
    target = position;
    target.z += horizontal.z * dt;
    if (!collides_at(target, chunk_manager)) position.z = target.z;
    else if (std::abs(horizontal.z) > 0.01f) blocked = true;

    if ((blocked || nav_jump) && m_on_ground && (m_memory_timer > 0.0f || context.prey_valid)) {
        m_vertical_velocity = 7.0f*m_effects.jump_factor();
        m_on_ground = false;
    }

    target = position;
    target.y += m_vertical_velocity * dt;
    if (collides_at(target, chunk_manager)) {
        if (m_vertical_velocity < 0.0f) m_on_ground = true;
        m_vertical_velocity = 0.0f;
    } else {
        position.y = target.y;
        m_on_ground = false;
    }

    m_mob.set_position(position);
    m_mob.update(dt);
    out.player_damage = damage;
    return out;
}

void Hostile_Mob::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const {
    m_mob.render(shader, view, projection, ambient_intensity);
}
