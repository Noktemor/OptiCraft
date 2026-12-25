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
#include "entities/hostile/Sun_Shelter.h"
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
#include "entities/hostile/Zombie_Door_Breach.h"
#include "entities/hostile/Hostile_Fall.h"
#include "entities/hostile/Heathwatch_Weaver.h"
#include "entities/hostile/Heathwatch_Wisp.h"
#include "mobs/navigation/Navigation_System.h"
#include "physics/Liquid_Physics.h"
class Chunk_Manager;

#include "entities/hostile/Hostile_Kind.h"
#include "entities/hostile/Natural_Hostile_Despawn.h"
#include "entities/hostile/Zombie_Variant.h"
#include "entities/hostile/Zombie_Reinforcement.h"
#include "entities/hostile/Witch_Potion.h"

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
    std::optional<glm::vec3> wolf_threat; // immutable resident observation from owner
    bool allow_daylight_burning = false;
    float daylight_strength = 1.0f;
    std::uintptr_t prey_token = 0;
    glm::vec3 separation{0.f};
    glm::vec3 prey_position{0.0f};    // центр лошади
    glm::vec3 prey_min{0.0f};         // хитбокс лошади
    glm::vec3 prey_max{0.0f};
    int difficulty=1; // simulation-owned difficulty for ranged cadence
    uint64_t combat_contact=0; // alternative exact actor, never player damage
};

// Что враг сделал за тик: удар по игроку (урон до брони) и/или удар по лошади.
struct Hostile_Result {
    int player_damage = 0;
    bool body_melee = false; // only an actual hostile-to-player contact, never a rune/shot/prey hit
    bool hit_horse = false;
    float horse_damage = 0.0f;
    bool explode=false, spore_charge=false, teleport=false, throw_potion=false, hop=false;
    Heathwatch_Weaver::Event rune=Heathwatch_Weaver::Event::None;
    Witch_Potion::Kind drink_started=Witch_Potion::Kind::None,drink_finished=Witch_Potion::Kind::None;
    float environmental_death_amount=0.f; // owner-only lethal admission after worker join
};

class Hostile_Mob {
public:
    std::string custom_name; // пусто, пока не применена бирка
    Hostile_Mob(Hostile_Kind kind, std::string name, const glm::vec3& spawn_position,unsigned tier=2, bool roll_equipment=true);

    Hostile_Kind kind() const { return m_kind; }
    uint16_t lightning_profile()const noexcept{return m_lightning_profile;}
    bool lightning_calm()const noexcept{return m_lightning_profile==1;}
    void restore_lightning_profile(unsigned value)noexcept{
        m_lightning_profile=m_kind==Hostile_Kind::Emberback&&value<=601?uint16_t(value):0;
        if(m_lightning_profile)set_natural_ambient(false);
    }
    void provoke_lightning(const glm::vec3& attacker){
        if(!m_lightning_profile||m_dying)return;
        m_lightning_profile=601;alert(attacker);
    }
    bool natural_ambient()const noexcept{return m_natural_ambient;}
    void set_natural_ambient(bool value)noexcept{
        m_natural_ambient=value&&Natural_Hostile_Despawn::ordinary(m_kind);
        if(!m_natural_ambient)m_natural_idle=0;
    }
    uint16_t natural_idle()const noexcept{return m_natural_idle;}
    void restore_natural_idle(unsigned ticks)noexcept{
        m_natural_idle=m_natural_ambient&&Natural_Hostile_Despawn::valid_idle(ticks)?uint16_t(ticks):0;
    }
    bool advance_natural_idle(bool outside,unsigned roll)noexcept{return Natural_Hostile_Despawn::advance_idle(m_natural_idle,outside,roll);}
    bool distance_despawnable()const{
        return m_natural_ambient&&!m_dying&&!m_split_pending&&!m_boat_id&&!m_compound_id&&
            !m_watch_post&&!m_village_rally&&!m_marsh_home&&custom_name.empty()&&!has_recoverable_equipment();
    }
    std::uint64_t contact_identity() const noexcept {return m_contact_identity;}
    uint64_t wisp_owner()const noexcept{return m_wisp_owner;}
    bool is_wisp()const noexcept{return m_kind==Hostile_Kind::HeathwatchWisp;}
    void arm_wisp(uint64_t owner)noexcept {if(is_wisp()){m_wisp_owner=owner;m_wisp_ticks=Heathwatch_Wisp::life_ticks;}}
    unsigned wisp_ticks()const noexcept{return m_wisp_ticks;}
    unsigned wisp_summon_cooldown()const noexcept{return m_wisp_summon_cooldown;}
    void note_wisp_summon()noexcept{m_wisp_summon_cooldown=Heathwatch_Wisp::summon_cooldown;}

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
    const Hostile_Stats& stats() const { return hostile_stats(m_kind,m_variant_tier); }

    unsigned slime_tier() const {return m_variant_tier;}
    unsigned variant_tier() const noexcept {return m_variant_tier;}
    // One short runtime alarm, not a persistent generation or residency request.
    void arm_stone_alarm() noexcept {
        if(m_kind==Hostile_Kind::StoneBorer&&!m_dying&&!m_stone_alarm_ticks)m_stone_alarm_ticks=20;
    }
    bool advance_stone_alarm(bool allow) noexcept {
        if(m_dying){m_stone_alarm_ticks=0;return false;}
        if(m_stone_alarm_ticks>1){--m_stone_alarm_ticks;return false;}
        if(m_stone_alarm_ticks==1&&allow){m_stone_alarm_ticks=0;return true;}
        return false;
    }
    bool young_zombie() const noexcept {return Zombie_Variant::is_young(m_kind,m_variant_tier);}
    bool advance_stone_hide(bool eligible,bool permit) noexcept {
        if(m_kind!=Hostile_Kind::StoneBorer)return false;
        // Never turn named, wounded, burning, mounted or alert owners into
        // a generic full-health nest with lost identity or effects.
        if(!eligible||m_dying||!m_on_ground||m_memory_timer>0.f||m_stone_alarm_ticks||
           m_boat_id||m_compound_id||!custom_name.empty()||m_health<stats().max_health||
           !m_effects.empty()){
            m_stone_hide_ticks=0;return false;
        }
        if(m_stone_hide_ticks<60)++m_stone_hide_ticks;
        if(m_stone_hide_ticks==60&&permit){m_stone_hide_ticks=0;return true;}
        return false;
    }
    bool splits_on_death() const {return m_split_pending;}
    unsigned split_children()const noexcept{return m_split_pending?m_split_children:0u;}
    void finish_split() noexcept {m_split_pending=false;m_split_children=0;}
    bool fits_at(const glm::vec3& p,const Chunk_Manager& chunks)const{return !collides_at(p,chunks);}
    const Heathwatch_Weaver::Cast& heathwatch_cast() const noexcept {return m_heathwatch_cast;}
    const std::optional<glm::vec3>& watch_post() const noexcept {return m_watch_post;}
    void set_watch_post(glm::vec3 p) noexcept {m_watch_post=p;}
    const std::optional<glm::ivec3>& village_rally() const noexcept {return m_village_rally;}
    void join_village_watch(glm::ivec3 street) noexcept {if(m_kind==Hostile_Kind::Zombie)m_village_rally=street;}
    const std::optional<glm::ivec3>& marsh_home() const noexcept {return m_marsh_home;}
    void set_marsh_home(glm::ivec3 p) noexcept {if(m_kind==Hostile_Kind::Witch)m_marsh_home=p;}

    Witch_Potion::Kind drinking_potion()const noexcept{return m_kind==Hostile_Kind::Witch&&!m_dying?m_witch_drink.kind:Witch_Potion::Kind::None;}
    bool load_model();
    void animate_storm_omen(float dt) {if(m_kind==Hostile_Kind::StormOmen)m_mob.update(dt);}

    // Возвращает урон, который враг нанёс игроку в этом тике (0 — не ударил).
    Hostile_Result update(float delta_time, const Chunk_Manager& chunk_manager, const Hostile_Context& context, Mob_Nav::System* nav = nullptr,
                          Death_Admission environmental_admission = {},bool defer_environmental_death=false);
    void render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const;

    // Тревога от товарища: видел игрока другой враг рядом — этот тоже идёт к нему.
    void alert(const glm::vec3& player_position);
    bool is_aggro() const { return !m_skeleton_wake.active()&&m_memory_timer>0.f; }
    uint64_t revenge_contact() const noexcept {return m_revenge_ticks?m_revenge_contact:0;}
    void clear_revenge() noexcept {
        if(!m_revenge_contact)return;
        m_revenge_contact=0;m_revenge_ticks=0;m_windup.cancel();m_memory_timer=0.f;
        m_navigation_agent.reset();
    }
    void advance_revenge() noexcept {if(m_revenge_ticks&&!--m_revenge_ticks)clear_revenge();}
    bool begin_revenge(uint64_t source,glm::vec3 at){
        if(!source||source==m_contact_identity||m_dying||m_village_rally||m_compound_id||
           (m_kind!=Hostile_Kind::Zombie&&m_kind!=Hostile_Kind::DuneWorn&&!skeleton_archer(m_kind)))return false;
        if(m_revenge_contact!=source){m_windup.cancel();m_navigation_agent.reset();}
        m_revenge_contact=source;m_revenge_ticks=240;alert(at);return true;
    }
    Zombie_Door_Breach::State& door_breach() noexcept {return m_door_breach;}
    uint8_t reinforcement_chance() const noexcept {return m_reinforcement_chance;}
    void restore_reinforcement(uint8_t chance) noexcept {
        if(m_kind==Hostile_Kind::Zombie&&Zombie_Reinforcement::valid(chance))m_reinforcement_chance=chance;
    }
    bool roll_reinforcement() {
        if(m_kind!=Hostile_Kind::Zombie)return false;
        m_reinforcement_chance=Zombie_Reinforcement::initialize(m_reinforcement_chance,m_rng);
        return Zombie_Reinforcement::passes(m_reinforcement_chance,std::uniform_int_distribution<unsigned>(0,99)(m_rng));
    }
    void reinforce_penalty() {
        if(m_kind!=Hostile_Kind::Zombie)return;
        m_reinforcement_chance=uint8_t(Zombie_Reinforcement::reduce(Zombie_Reinforcement::initialize(m_reinforcement_chance,m_rng)));
    }

    bool skeleton_resting() const noexcept {return m_skeleton_wake.active();}
    bool skeleton_dormant() const noexcept {return m_skeleton_wake.dormant();}
    Skeleton_Wake::Rest saved_skeleton_rest() const noexcept {return m_skeleton_wake.saved();}
    bool settle_skeleton(Skeleton_Wake::Rest pose,float yaw,const Chunk_Manager& chunks);
    void restore_wild(float hp,float yaw){m_health=std::clamp(hp,.01f,stats().max_health);m_mob.set_yaw_degrees(yaw);}
    bool burns_in_daylight() const;
    bool roll_burning_contact(int difficulty);
    bool daylight_fire() const {return m_daylight_fire&&!m_dying;}
    std::optional<glm::ivec3> take_farmland_impact() noexcept {return m_fall.take_farmland();}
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
    uint64_t boat_id()const noexcept{return m_boat_id;}
    static constexpr bool boat_kind(Hostile_Kind k,unsigned tier)noexcept{
        return k==Hostile_Kind::Zombie||k==Hostile_Kind::DuneWorn||skeleton_archer(k)||
            k==Hostile_Kind::Witch||k==Hostile_Kind::MineSpinner||(k==Hostile_Kind::Slime&&tier<=1);
    }
    bool boat_humanoid()const noexcept{return m_kind==Hostile_Kind::Zombie||m_kind==Hostile_Kind::DuneWorn||m_kind==Hostile_Kind::Witch||skeleton_archer(m_kind);}
    bool boat_eligible()const noexcept;
    bool seat_in_boat(uint64_t id,glm::vec3 feet,float yaw)noexcept;
    void leave_boat(glm::vec3 feet)noexcept;
    float body_height()const noexcept{return stats().height-(m_boat_id&&boat_humanoid()?(skeleton_archer(m_kind)?.33f:m_kind==Hostile_Kind::Witch?.35f:.47f)*m_mob.get_scale():0.f);}
    // A snowball contact contributes only a small horizontal impulse.
    // Do not clear fall history, rider jump state or vertical velocity.
    void projectile_nudge(glm::vec3 velocity) noexcept {
        m_knockback={velocity.x,0.f,velocity.z};
        m_navigation_agent.reset();
    }
    void fishing_pull(glm::vec3 velocity) noexcept {
        m_knockback={velocity.x,0.f,velocity.z};
        m_vertical_velocity=std::max(m_vertical_velocity,velocity.y);
        m_navigation_agent.reset();m_on_ground=false;m_fall.clear();
    }
    void piston_displace(glm::vec3 delta,bool slime) { m_mob.set_position(get_position()+delta); m_navigation_agent.reset(); m_on_ground=false; m_fall.clear(); if(slime&&delta.y!=0)m_vertical_velocity=delta.y>0?20.f:-20.f; }
    const std::string& get_name() const { return m_name; }
    bool equip(Mob_Equipment_Slot slot, const Item_Stack& item) { return m_mob.equip(slot, item); }
    void restore_equipment(Mob_Equipment&& gear) noexcept {m_mob.restore_equipment(std::move(gear));refresh_held_weapon();}
    void roll_spawn_weapon(int difficulty);
    const Item_Stack* held_weapon()const noexcept;
    float attack_power()const;
    bool weapon_visual_ready()const noexcept{return bool(m_held_weapon);}
    std::optional<glm::mat4> held_weapon_pose()const;
    bool has_recoverable_armor() const {
        const auto* gear=equipment();
        return !m_dying&&gear&&gear->recoverable_armor!=0;
    }
    bool has_recoverable_equipment()const{
        const auto* gear=equipment();
        return !m_dying&&gear&&(gear->recoverable_armor||gear->recoverable_weapon);
    }
    bool recovered_weapon()const noexcept{const auto* gear=equipment();return gear&&gear->recoverable_weapon;}
    bool can_equip_weapon(const Item_Stack& source)const{
        const auto* gear=equipment();
        return !m_dying&&!m_village_rally&&m_kind==Hostile_Kind::Zombie&&gear&&gear->can_equip_weapon(source);
    }
    bool equip_weapon_from(Item_Stack& source){
        if(!can_equip_weapon(source))return false;
        const bool release_natural=held_weapon()&&!recovered_weapon()&&
            Mob_Equipment::natural_upgrade_release(std::uniform_int_distribution<unsigned>(0,9999)(m_rng));
        if(!m_mob.equip_weapon_from(source,release_natural))return false;
        refresh_held_weapon();return true;
    }
    bool can_upgrade_armor(const Item_Stack& source)const{
        const auto* gear=equipment();
        return !m_dying&&!m_village_rally&&(m_kind==Hostile_Kind::Zombie||m_kind==Hostile_Kind::Skeleton)&&gear&&gear->can_upgrade_armor(source);
    }
    bool upgrade_armor_from(Item_Stack& source){
        if(!can_upgrade_armor(source))return false;
        const auto slot=get_block_props(source.type).armor_slot;
        const auto i=Mob_Equipment::first_armor+std::size_t(slot)-std::size_t(Armor_Slot::Head);
        const auto* gear=equipment();
        const bool natural=!gear->slots[i].is_empty()&&!(gear->recoverable_armor&(1u<<(i-Mob_Equipment::first_armor)));
        const bool release=natural&&Mob_Equipment::natural_upgrade_release(std::uniform_int_distribution<unsigned>(0,9999)(m_rng));
        return m_mob.upgrade_armor_from(source,release);
    }
    bool equip_armor_from(Item_Stack& source) {
        return !m_village_rally&&(m_kind==Hostile_Kind::Zombie||m_kind==Hostile_Kind::Skeleton)&&m_mob.equip_armor_from(source);
    }
    const Mob_Equipment* equipment() const { return m_mob.equipment(); }
    // Точка, откуда враг смотрит (для проверки луча).
    glm::vec3 get_eye() const { return m_mob.get_position() + glm::vec3(0.f,
        m_skeleton_wake.active()?.49f:body_height()*.8f,0.f); }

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
    float magic_damage_factor() const noexcept {return m_kind==Hostile_Kind::Witch?.15f:1.f;}
    bool take_magic_damage(float amount,Death_Admission admission={});
    bool take_snowball_damage(float amount,glm::vec3 direction,Death_Admission admission={});
    bool is_dying() const { return m_dying; }
    bool kill() {
        if (m_dying) return false;
        m_split_pending=false;m_split_children=0; m_health = 0.0f; m_dying = true; m_death_timer = 0.0f; m_knockback = glm::vec3(0.0f);
        return true;
    }
    bool is_removable() const { return m_dying && m_death_timer >= stats().death_seconds; }

    const Mob& beacon_visual() const noexcept {return m_mob;}

private:
    Hostile_Kind m_kind;
    uint16_t m_lightning_profile=0; // 0 original; 1 calm; 2..601 remaining anger ticks + 1
    uint16_t m_natural_idle=0;
    bool m_natural_ambient=false; // true only for ordinary environmental spawn
    const std::uint64_t m_contact_identity; // process-local; never serialized or inferred from position
    uint64_t m_revenge_contact=0; // transient live contact identity
    unsigned m_revenge_ticks=0;
    unsigned m_variant_tier=2;
    uint8_t m_reinforcement_chance=Zombie_Reinforcement::unrolled;
    bool m_split_pending=false;
    uint8_t m_split_children=0; // selected once, only at committed parent death
    uint64_t m_compound_id=0,m_boat_id=0;
    bool m_web_mount=false,m_web_riding=false,m_bird_riding=false;
    std::string m_name;
    Mob m_mob;
    std::shared_ptr<Mob_Model> m_boat_standing_asset; // unrigged witch only
    Skeleton_Wake::State m_skeleton_wake;
    std::unique_ptr<Mob> m_held_weapon;
    Block_Types m_held_weapon_type=Block_Types::Air;
    int m_weapon_joint=-1;
    void refresh_held_weapon()noexcept;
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
    Sun_Shelter::State m_sun_shelter; // ephemeral resident daylight escape goal
    float m_memory_timer = 0.0f;
    glm::vec3 m_target_position{0.0f};
    uint8_t m_stone_alarm_ticks=0,m_stone_hide_ticks=0;
    Zombie_Door_Breach::State m_door_breach;
    unsigned m_attack_cooldown = 0;
    Mob_Combat::Windup m_windup;
    Hostile_Rules::Fuse m_fuse;
    Witch_Potion::State m_witch_drink;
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
    uint64_t m_wisp_owner=0;
    unsigned m_wisp_ticks=0,m_wisp_summon_cooldown=0;

    float m_vertical_velocity = 0.0f;
    bool m_on_ground = false;
    Hostile_Fall::State m_fall;
    Liquid_Physics::Breath m_breath;
    float m_daylight_burn_progress = 0.0f;
    bool m_daylight_fire=false; // presentation only; sampled from the current tick

    void set_walking(bool walking);
    void roll_spawn_equipment();
    void play_clip(const char* name, bool loop = true);
    bool collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const;
};


#endif //OPTICRAFT_HOSTILE_MOB_H
