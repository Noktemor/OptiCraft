//
// Created by noktemor on 15.10.2026.
//
//
// Hostile_Mob — враждебный моб: зомби и скелет. Поведение одно (бежать к игроку и бить в упор),
// отличаются модель и числа (см. hostile_stats()). Чтобы добавить ещё одного врага — добавить
// значение в Hostile_Kind и строку в таблицу в Hostile_Mob.cpp.
//
// Обнаружение делает Mobs_Update (дистанция + луч через блоки) и передаёт флаг player_seen в
// update(). Сам моб тревогу от товарищей получает через alert() — тогда он тоже бежит к игроку,
// даже если его самого игрок не видит. Так враги идут толпой.
//
// Модель: assets/mobs/zombie.glb или skeleton.glb. Ожидаются клипы Idle и Walk; Attack —
// необязательный (если его нет, удар просто происходит без анимации).
//
#ifndef OPTICRAFT_HOSTILE_MOB_H
#define OPTICRAFT_HOSTILE_MOB_H


#include <glm/glm.hpp>
#include "mobs/Death_Admission.h"
#include <algorithm>
#include <cstdint>
#include "entities/effects/Status_Effects.h"
#include <random>
#include <optional>
#include <string>
#include "mobs/Mob.h"
#include "mobs/Mob_Attack_Timing.h"
#include "entities/hostile/Hostile_Rules.h"
#include "entities/hostile/Heathwatch_Weaver.h"
#include "mobs/navigation/Navigation_System.h"
#include "physics/Liquid_Physics.h"
class Chunk_Manager;

#include "entities/hostile/Hostile_Kind.h"

struct Hostile_Stats {
    const char* label;
    const char* model_path;
    int min_count;
    float spawn_radius_min;
    float spawn_radius_max;
    float walk_speed;       // блуждание
    float run_speed;        // погоня
    float detect_range;     // на таком расстоянии видит игрока (вдвое меньше, если он крадётся)
    float width;
    float height;
    float max_health;
    float attack_damage;    // HP за удар по игроку
    float attack_reach;     // горизонтальная дистанция до игрока, с которой бьёт
    float attack_cooldown;
    float invulnerable_seconds;
    float death_seconds;
    // Умеет плавать? Нет — тонет (без всплытия и без гребков), см. Liquid_Physics.
    bool can_swim;
};

const Hostile_Stats& hostile_stats(Hostile_Kind kind, unsigned tier=2);

// Что врагу известно о мире в этом тике (заполняет Mobs_Update).
struct Hostile_Context {
    glm::vec3 player_position{0.0f};  // ноги игрока
    bool player_alive = true;
    bool wake_requested = false;
    bool web_carried = false; // a live supported rider uses ordinary aim/attack, but not walk/fall
    bool player_seen = false;         // видит ли этот враг игрока прямо сейчас (дистанция и луч)
    float player_speed = 0.0f;        // горизонтальная скорость игрока, блоков/с: от неё растёт урон удара
    // false — игрока в этот момент не трогать (паук днём). Враги с обычной логикой — всегда true.
    bool player_targetable = true;
    // Добыча — лошадь (паук её бьёт). Если valid, враг гонится за ней, а не за игроком.
    bool prey_valid = false;
    bool prey_seen = false;
    bool allow_daylight_burning = false;
    float daylight_strength = 1.0f;
    std::uintptr_t prey_token = 0;
    glm::vec3 separation{0.f};
    glm::vec3 prey_position{0.0f};    // центр лошади
    glm::vec3 prey_min{0.0f};         // хитбокс лошади
    glm::vec3 prey_max{0.0f};
};

// Что враг сделал за тик: удар по игроку (урон до брони) и/или удар по лошади.
struct Hostile_Result {
    int player_damage = 0;
    bool body_melee = false; // only an actual hostile-to-player contact, never a rune/shot/prey hit
    bool hit_horse = false;
    float horse_damage = 0.0f;
    bool explode=false, spore_charge=false, teleport=false, throw_potion=false, hop=false;
    Heathwatch_Weaver::Event rune=Heathwatch_Weaver::Event::None;
};

class Hostile_Mob {
public:
    std::string custom_name; // пусто, пока не применена бирка
    Hostile_Mob(Hostile_Kind kind, std::string name, const glm::vec3& spawn_position,unsigned tier=2, bool roll_equipment=true);

    Hostile_Kind kind() const { return m_kind; }
    std::uint64_t contact_identity() const noexcept {return m_contact_identity;}
    uint64_t compound_id() const noexcept {return m_compound_id;}
    void set_compound_id(uint64_t id) noexcept {m_compound_id=id;}
    bool web_riding() const noexcept {return m_web_riding;}
    bool web_mount() const noexcept {return m_web_mount;}
    void set_web_mount(bool b) noexcept {m_web_mount=b&&m_kind==Hostile_Kind::Spider;}
    bool set_web_riding(bool b) noexcept {
        if(m_web_riding==b)return true;
        if(!set_spider_riding_pose(b))return false;
        m_web_riding=b;
        m_navigation_agent.reset();m_knockback=glm::vec3(0.f);m_vertical_velocity=0.f;
        if(!b)m_windup.cancel();
        return true;
    }
    void place_web_rider(glm::vec3 p) noexcept {m_mob.set_position(p);}
    bool bird_riding() const noexcept{return m_bird_riding;}
    bool set_bird_riding(bool mounted) noexcept;
    const Hostile_Stats& stats() const { return hostile_stats(m_kind,m_slime_tier); }

    unsigned slime_tier() const {return m_slime_tier;}
    bool splits_on_death() const {return m_split_pending;}
    void finish_split() noexcept {m_split_pending=false;}
    bool fits_at(const glm::vec3& p,const Chunk_Manager& chunks)const{return !collides_at(p,chunks);}
    const Heathwatch_Weaver::Cast& heathwatch_cast() const noexcept {return m_heathwatch_cast;}
    const std::optional<glm::vec3>& watch_post() const noexcept {return m_watch_post;}
    void set_watch_post(glm::vec3 p) noexcept {m_watch_post=p;}
    const std::optional<glm::ivec3>& village_rally() const noexcept {return m_village_rally;}
    void join_village_watch(glm::ivec3 street) noexcept {if(m_kind==Hostile_Kind::Zombie)m_village_rally=street;}
    const std::optional<glm::ivec3>& marsh_home() const noexcept {return m_marsh_home;}
    void set_marsh_home(glm::ivec3 p) noexcept {if(m_kind==Hostile_Kind::Witch)m_marsh_home=p;}

    bool load_model();
    void animate_storm_omen(float dt) {if(m_kind==Hostile_Kind::StormOmen)m_mob.update(dt);}

    // Возвращает урон, который враг нанёс игроку в этом тике (0 — не ударил).
    Hostile_Result update(float delta_time, const Chunk_Manager& chunk_manager, const Hostile_Context& context, Mob_Nav::System* nav = nullptr,
                          Death_Admission environmental_admission = {});
    void render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const;

    // Тревога от товарища: видел игрока другой враг рядом — этот тоже идёт к нему.
    void alert(const glm::vec3& player_position);
    bool is_aggro() const { return !m_skeleton_wake.active()&&m_memory_timer>0.f; }
    bool skeleton_resting() const noexcept {return m_skeleton_wake.active();}
    bool skeleton_dormant() const noexcept {return m_skeleton_wake.dormant();}
    Skeleton_Wake::Rest saved_skeleton_rest() const noexcept {return m_skeleton_wake.saved();}
    bool settle_skeleton(Skeleton_Wake::Rest pose,float yaw,const Chunk_Manager& chunks);
    void restore_wild(float hp,float yaw){m_health=std::clamp(hp,.01f,stats().max_health);m_mob.set_yaw_degrees(yaw);}
    bool burns_in_daylight() const;
    bool daylight_fire() const {return m_daylight_fire&&!m_dying;}
    bool innate_fire_immunity() const { return m_kind==Hostile_Kind::Emberback || m_kind==Hostile_Kind::BasaltHopper; }
    bool has_sun_protection() const;
    int armor_points() const;
    float wild_yaw()const{return m_mob.get_yaw_degrees();}
    float get_health() const { return m_health; }
    void heal_potion(int hp) noexcept {if(hp>0&&!is_dying())m_health=std::min(float(stats().max_health),m_health+float(hp));}
    Status_Effects& effects() { return m_effects; }
    const Status_Effects& effects() const { return m_effects; }
    float get_attack_cooldown() const { return static_cast<float>(m_attack_cooldown) * 0.05f; }
    bool can_strike_villager()const noexcept;
    void record_villager_strike();

    bool set_spider_riding_pose(bool mounted) noexcept {
        return m_kind==Hostile_Kind::Skeleton && m_mob.set_spider_riding_pose(mounted);
    }
    const glm::vec3& get_position() const { return m_mob.get_position(); }
    void piston_displace(glm::vec3 delta,bool slime) { m_mob.set_position(get_position()+delta); m_navigation_agent.reset(); m_on_ground=false; if(slime&&delta.y!=0)m_vertical_velocity=delta.y>0?20.f:-20.f; }
    const std::string& get_name() const { return m_name; }
    bool equip(Mob_Equipment_Slot slot, const Item_Stack& item) { return m_mob.equip(slot, item); }
    void restore_equipment(Mob_Equipment&& gear) noexcept {m_mob.restore_equipment(std::move(gear));}
    bool has_recoverable_armor() const {
        const auto* gear=equipment();
        return !m_dying&&gear&&gear->recoverable_armor!=0;
    }
    bool equip_armor_from(Item_Stack& source) {
        return !m_village_rally&&(m_kind==Hostile_Kind::Zombie||m_kind==Hostile_Kind::Skeleton)&&m_mob.equip_armor_from(source);
    }
    const Mob_Equipment* equipment() const { return m_mob.equipment(); }
    // Точка, откуда враг смотрит (для проверки луча).
    glm::vec3 get_eye() const { return m_mob.get_position() + glm::vec3(0.f,
        m_skeleton_wake.active()?.49f:stats().height*.8f,0.f); }

    glm::vec3 get_hitbox_min() const;
    glm::vec3 get_hitbox_max() const;
    void compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const;
    Mob_Hit_Result raycast_body_part(const glm::vec3& eye, const glm::vec3& direction, float reach) const {
        return m_mob.raycast_body_part(eye, direction, reach);
    }
    // Удар игрока. Враг после удара начинает преследовать атакующего.
    bool take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission = {});
    // Урон среды (утопление): без отбрасывания и без злости на кого-то. Возвращает true, если умер.
    bool take_drowning_damage(float amount,Death_Admission admission={});
    bool is_dying() const { return m_dying; }
    bool kill() {
        if (m_dying) return false;
        m_split_pending=false; m_health = 0.0f; m_dying = true; m_death_timer = 0.0f; m_knockback = glm::vec3(0.0f);
        return true;
    }
    bool is_removable() const { return m_dying && m_death_timer >= stats().death_seconds; }

    const Mob& beacon_visual() const noexcept {return m_mob;}

private:
    Hostile_Kind m_kind;
    const std::uint64_t m_contact_identity; // process-local; never serialized or inferred from position
    unsigned m_slime_tier=2;
    bool m_split_pending=false;
    uint64_t m_compound_id=0;
    bool m_web_mount=false,m_web_riding=false,m_bird_riding=false;
    std::string m_name;
    Mob m_mob;
    Skeleton_Wake::State m_skeleton_wake;
    std::unique_ptr<Mob> m_archer_bow;
    std::array<int,2> m_bow_joints{-1,-1};
    glm::mat4 m_bow_floor{1.f};
    std::array<float,3> m_bow_pickup{.57f,.08f,.041f};
    Mob_Nav::Agent m_navigation_agent;
    std::mt19937 m_rng;

    float m_health;
    Status_Effects m_effects;
    float m_invulnerable_timer = 0.0f;
    float m_hurt_flash_timer = 0.0f;
    glm::vec3 m_knockback{0.0f};
    bool m_dying = false;
    float m_death_timer = 0.0f;

    // Погоня: помнит игрока memory_seconds после того, как потеряла его из виду.
    float m_memory_timer = 0.0f;
    glm::vec3 m_target_position{0.0f};
    unsigned m_attack_cooldown = 0;
    Mob_Combat::Windup m_windup;
    Hostile_Rules::Fuse m_fuse;
    bool m_teleport_requested=false;
    unsigned m_hop_cooldown=0;

    // Навигация/застревание теперь отслеживаются в m_navigation_agent (A*).

    // Блуждание, когда никого не преследует.
    bool m_walking = false;
    float m_state_timer = 2.0f;
    glm::vec3 m_walk_direction{1.0f, 0.0f, 0.0f};
    glm::vec3 m_wander_target{0.0f};
    std::optional<glm::vec3> m_watch_post;
    std::optional<glm::ivec3> m_marsh_home,m_village_rally;
    Heathwatch_Weaver::Cast m_heathwatch_cast;

    float m_vertical_velocity = 0.0f;
    bool m_on_ground = false;
    Liquid_Physics::Breath m_breath;
    float m_daylight_burn_progress = 0.0f;
    bool m_daylight_fire=false; // presentation only; sampled from the current tick

    void set_walking(bool walking);
    void roll_spawn_equipment();
    void play_clip(const char* name, bool loop = true);
    bool collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const;
};


#endif //OPTICRAFT_HOSTILE_MOB_H
