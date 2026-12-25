//
// Horse — лошадь в мире: визуал (Mob) + поведение (Horse_AI) + физика, приручение и езда с дрифтом.
//
// Схема из гайда по ИИ коня: три слоя —
//   1) свободная жизнь (Horse_AI: Idle/Wander/Graze/Happy/Scared/Sleep/Flee),
//   2) приручение (сел на дикую — она брыкается; удержался или повезло — приручена),
//   3) езда (Ridden): руль к направлению камеры, W/S — газ/тормоз, ПРОБЕЛ — прыжок, CTRL — ручник = дрифт.
//
// Модели экипируемых лошадей, ослов и мулов имеют Idle/Walk/Eat/Sleep/Happy.
// Сочленения шеи, ног и хвоста дополняют процедурные наклон корпуса, прыжки и падение при смерти.
// Привязки попон и сумок остаются в координатах неподвижного корпуса.
//
// Horse НЕ знает про Player/Input: Game передаёт контекст (где игрок) и ввод всадника, а после
// update() забирает get_seat_position() для игрока и флаг consume_throw_request() (сбросила ли
// всадника). Так физика лошади не зависит от устройства Player.
//
#ifndef OPTICRAFT_HORSE_H
#define OPTICRAFT_HORSE_H

#include "entities/animals/Horse_Jump_Charge.h"
#include "entities/animals/Equine_Jump_Profile.h"
#include "entities/animals/Equine_Attribute_Profile.h"
#include "entities/animals/Equine_Coat.h"
#include "utils/configs/Config_Mobs.h"
#include <glm/glm.hpp>
#include "mobs/Death_Admission.h"
#include "mobs/Motion_Death.h"
#include "mobs/Animal_Lead.h"
#include "entities/effects/Status_Effects.h"
#include <random>
#include <memory>
#include <optional>
#include <vector>
#include "entities/animals/ai/Horse_AI.h"
#include "mobs/Mob.h"
#include "mobs/navigation/Navigation_System.h"
#include "entities/animals/Breeding.h"
#include "entities/animals/Equine_Kind.h"
#include "physics/Liquid_Physics.h"
#include "physics/Mob_Fall_Landing.h"
#include "world/blocks/Block_Types.h"
#include "entities/animals/Horse_Barding.h"
class Chunk_Manager;
struct Block_Entity;
struct Item_Stack;

// Что лошадь должна знать об игроке, когда на ней НЕ сидят (страх/слежение за хозяином).
struct Horse_Context {
    glm::vec3 player_position{0.0f};
    bool player_sneaking = false;   // крадущегося игрока дикая лошадь не пугается
    bool player_alive = true;
    // Добыча — паук рядом (ближайший). Лошадь без всадника идёт к нему и бьёт, если он в досягаемости.
    bool prey_valid = false;
    glm::vec3 prey_min{0.0f};   // хитбокс паука
    glm::vec3 prey_max{0.0f};
    bool caravan_active=false; // Active with no goal means wait, never wander.
    std::optional<glm::vec3> caravan_goal;
    float caravan_ride_cap=0.f; // Only owner-validated ridden caravan leader.

};

// Ввод всадника, уже переведённый Game в «язык лошади».
struct Horse_Ride_Input {
    glm::vec3 wish_dir{0.0f};  // горизонтальный единичный вектор желаемого курса; (0,0,0) — не рулить
    float throttle = 0.0f;     // +1 — W (газ), -1 — S (тормоз/задний ход)
    float vertical = 0.f; // continuous flight input for slime carriers
    bool jump = false;         // фронт клавиши пробела
    bool handbrake = false;    // Ctrl, удержание — ручник: сцепление падает, лошадь скользит боком (дрифт)
    bool sprint_toggle = false; // Ctrl, короткий клик — переключить бег (фронт, не удержание)
    bool jump_held=false;
    bool controls_active=false;
};

// Результат удара лошади. Horse не знает, кого бьёт (Player/моб): Game применяет результат сам,
// например player.take_damage(static_cast<int>(std::ceil(r.damage))) и импульс r.knockback.
struct Horse_Attack_Result {
    bool hit = false;                // false — удар не состоялся (кулдаун, мертва, далеко, ...)
    float damage = 0.0f;             // HP урона (0, если hit == false)
    glm::vec3 knockback{0.0f};       // импульс для цели (горизонталь + небольшой подброс)
};

class Horse {
public:
    std::string custom_name; // пусто, пока не применена бирка
    Horse(std::string name, const glm::vec3& spawn_position,bool pack_donkey=false);
    Horse(std::string name, const glm::vec3& spawn_position,Equine::Kind kind);
    bool load_equine_model();
    uint8_t coat()const noexcept{return m_coat;}
    uint8_t jump_grade()const noexcept{return m_jump_grade;}
    uint8_t attribute_profile()const noexcept{return m_attribute_profile;}
    float max_health()const noexcept{return Equine_Attribute_Profile::maximum_health(Config::horse_max_health,m_attribute_profile);}
    bool set_attribute_profile(uint8_t profile,bool fresh=false)noexcept{
        if(!Equine_Attribute_Profile::valid(profile)||(m_equine_kind==Equine::Kind::Storm&&profile))return false;
        m_attribute_profile=profile;m_health=fresh?max_health():std::min(m_health,max_health());return true;
    }
    void randomize_attributes(){if(m_equine_kind!=Equine::Kind::Storm)set_attribute_profile(Equine_Attribute_Profile::sample(m_rng),true);}
    bool set_jump_grade(uint8_t grade)noexcept{
        if(!Equine_Jump_Profile::valid(grade)||(m_equine_kind==Equine::Kind::Storm&&grade))return false;
        m_jump_grade=grade;return true;
    }
    void randomize_jump(){if(m_equine_kind!=Equine::Kind::Storm)m_jump_grade=Equine_Jump_Profile::sample(m_rng);}
    bool set_coat(uint8_t coat) noexcept {if(!Equine_Coat::valid(coat)||(m_equine_kind!=Equine::Kind::Horse&&coat))return false;m_coat=coat;return true;}
    void randomize_coat(){if(m_equine_kind==Equine::Kind::Horse)m_coat=Equine_Coat::sample(m_rng);}
    Equine::Kind equine_kind()const noexcept{return m_equine_kind;}
    bool is_pack_donkey()const noexcept{return m_equine_kind==Equine::Kind::Donkey;}
    bool is_mule()const noexcept{return m_equine_kind==Equine::Kind::Mule;}
    bool is_storm()const noexcept{return m_equine_kind==Equine::Kind::Storm;}
    bool is_pack_animal()const noexcept{return Equine::carries_pack(m_equine_kind);}
    Equine::Parent breeding_parent()const noexcept {
        return {m_equine_kind,m_last_food,!m_dying&&m_breeding.in_love(),m_tamed,m_has_rider};
    }
    const std::shared_ptr<Block_Entity>& pack_cargo()const noexcept{return m_pack_cargo;}
    bool can_attach_pack()const noexcept{
        return is_pack_animal()&&m_tamed&&!m_dying&&!m_has_rider&&!is_baby()&&!m_pack_cargo;
    }
    bool attach_pack();
    bool restore_pack(const std::vector<Item_Stack>& slots);
    // Outstanding content belongs to this animal until a world drop is reserved.
    void clear_pack_cargo()noexcept;

    bool load_model(const std::string& glb_path);

    void update(float delta_time, const Chunk_Manager& chunk_manager,
                const Horse_Context& context, const Horse_Ride_Input& ride_input, Mob_Nav::System* nav = nullptr, bool advance_age=true,bool defer_motion_death=false);
    void tick_breeding(float dt);
    void render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const;

    const glm::vec3& get_position() const { return m_mob.get_position(); }
    // A snowball contact contributes only a small horizontal impulse.
    // Do not clear fall history, rider jump state or vertical velocity.
    void projectile_nudge(glm::vec3 velocity) noexcept {
        m_knockback={velocity.x,0.f,velocity.z};
        m_navigation_agent.reset();
    }
    void fishing_pull(glm::vec3 velocity) noexcept {
        m_knockback={velocity.x,0.f,velocity.z};
        m_vertical_velocity=std::max(m_vertical_velocity,velocity.y);
        m_navigation_agent.reset();m_on_ground=false;m_fall.clear();m_rider_jump_origin.reset();
    }
    void piston_displace(glm::vec3 delta,bool slime) { m_mob.set_position(get_position()+delta); m_navigation_agent.reset(); m_on_ground=false; m_fall.clear(); m_rider_jump_origin.reset(); if(slime&&delta.y!=0)m_vertical_velocity=delta.y>0?20.f:-20.f; if(slime){if(delta.x!=0)m_ride_velocity.x=(delta.x>0?20.f:-20.f);if(delta.z!=0)m_ride_velocity.z=(delta.z>0?20.f:-20.f);} }
    void relocate_for_portal(const glm::vec3& position) {
        m_navigation_agent.reset();m_mob.set_position(position);m_barding_before=position;m_on_ground=false;m_fall.clear();m_rider_jump_origin.reset();
        m_ride_velocity=glm::vec3(0);m_vertical_velocity=0;
    }
    const Horse_AI& get_ai() const { return m_ai; }

    // --- Езда ------------------------------------------------------------------------
    bool has_rider() const { return m_has_rider; }
    float jump_charge() const noexcept {return m_jump_charge.progress();}
    bool is_tamed() const { return m_tamed; }
    bool saddled()const noexcept{return m_saddled;}
    bool can_control_rider()const noexcept{return m_tamed&&(is_storm()||m_saddled);}
    bool can_wear_saddle()const noexcept{return m_tamed&&!is_storm()&&!is_baby()&&!m_dying&&!m_has_rider&&!m_saddled;}
    bool equip_saddle()noexcept{if(!can_wear_saddle())return false;m_saddled=true;m_barding_before=get_position();return true;}
    void clear_saddle()noexcept{m_saddled=false;}
    Block_Types barding() const noexcept {return m_barding;}
    bool can_wear_barding() const noexcept {
        return m_equine_kind==Equine::Kind::Horse&&m_tamed&&!is_baby()&&!m_dying&&!m_has_rider&&m_barding==Block_Types::Air;
    }
    bool equip_barding(Block_Types type) noexcept {
        if(!can_wear_barding()||!Horse_Barding::is(type))return false;
        m_barding=type;m_barding_before=get_position();return true;
    }
    // Called only by the simulation owner after a return/drop is committed or reserved.
    void clear_barding() noexcept {m_barding=Block_Types::Air;}
    glm::vec3 barding_before() const noexcept {return m_barding_before;}
    float barding_roll() const noexcept {return m_roll;}
    void restore_tamed(float hp,float yaw,const Breeding_State& breeding,Block_Types last,Block_Types a,Block_Types b);
    bool is_drifting() const { return m_drifting; }
    bool is_sprinting() const { return m_sprinting; }
    // Скорость по земле, блоков/сек (для отладки/HUD).
    float get_speed() const { return glm::length(m_ride_velocity); }
    // Посадить всадника. false — уже занята или умирает. Дикая переходит в Taming, своя — в Ridden.
    bool mount();
    // Всадник слез (или Game снял его по другой причине — телепорт, смерть игрока).
    void dismount(const glm::vec3& rider_position);
    // true один раз, если лошадь только что сбросила всадника сама (провалила приручение) —
    // Game снимает игрока и зовёт dismount().
    bool consume_throw_request() { const bool r = m_throw_request; m_throw_request = false; return r; }
    // Куда сажать игрока (с лёгкой тряской, пока лошадь брыкается).
    glm::vec3 get_seat_position() const;
    float get_yaw_degrees() const { return m_mob.get_yaw_degrees(); }

    // --- Размножение и еда -----------------------------------------------------------
    // Лошади едят сырую конину, пшеницу и морковь.
    static bool accepts_food(Block_Types item);
    Breeding_State& breeding() { return m_breeding; }
    const Breeding_State& breeding() const { return m_breeding; }
    bool is_baby() const { return m_breeding.is_baby(); }
    std::optional<glm::ivec3> take_farmland_impact() noexcept {return m_fall.take_farmland();}
    void seek_towards(const glm::vec3& target);
    Animal_Lead::State leash;
    void lead_goal(std::optional<glm::vec3> goal) {
        if(bool(goal)!=bool(m_lead_goal))m_navigation_agent.reset();
        m_lead_goal=goal;
    }
    // Only free horses react; a ridden horse remains controllable by its rider.
    void on_nearby_threat(const glm::vec3& attacker, bool witnessed_kill);
    // Накормить. Запоминает ПОСЛЕДНЮЮ съеденную еду (см. get_last_food) и, если можно, запускает
    // «любовь». true — еда принята (Game списывает предмет).
    bool feed(Block_Types food);
    bool feed_hay() noexcept; // Nutrition only: never changes breeding provenance.
    bool force_breeding() noexcept;
    // Последняя съеденная лошадью еда (Air — ещё ничего не ела). Нужна, чтобы знать, из-за чего
    // лошадь размножилась: конины или другого доступного ей питания.
    Block_Types get_last_food() const { return m_last_food; }
    // Что последними ели родители жеребёнка в момент зачатия (Air — дикая лошадь без родителей).
    Block_Types get_parent_food_a() const { return m_parent_food_a; }
    Block_Types get_parent_food_b() const { return m_parent_food_b; }
    void set_parent_foods(Block_Types a, Block_Types b) { m_parent_food_a = a; m_parent_food_b = b; }
    // Появился ли жеребёнок благодаря конине (хотя бы один из родителей последним ел её).
    bool born_from_horse_meat() const {
        return m_parent_food_a == Block_Types::Raw_Horse_Meat || m_parent_food_b == Block_Types::Raw_Horse_Meat;
    }

    // --- Бой -------------------------------------------------------------------------
    glm::vec3 get_hitbox_min() const;
    glm::vec3 get_hitbox_max() const;
    void compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const;
    Mob_Hit_Result raycast_body_part(const glm::vec3& eye, const glm::vec3& direction, float reach) const {
        return m_mob.raycast_body_part(eye, direction, reach);
    }
    bool take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission = {});
    // Урон среды (утопление): без отбрасывания. Возвращает true, если умерла.
    bool take_drowning_damage(float amount,Death_Admission admission={});
    void restore_wild(float hp,float yaw,const Breeding_State& b,Block_Types last,Block_Types a,Block_Types c){restore_tamed(std::clamp(hp,.01f,max_health()),yaw,b,last,a,c);m_tamed=false;m_taming_progress=0.f;}
    float get_health() const { return m_health; }
    void heal_potion(int hp) noexcept {if(hp>0&&!is_dying())m_health=std::min(max_health(),m_health+float(hp));}
    Status_Effects& effects() { return m_effects; }
    const Status_Effects& effects() const { return m_effects; }
    float get_taming_progress() const { return m_taming_progress; }
    float take_motion_death() noexcept{return m_motion_death.take();}
    bool is_dying() const { return m_dying; }
    bool kill() {
        if (m_dying) return false;
        m_health = 0.0f;
        m_dying = true;
        m_death_timer = 0.0f;
        m_knockback = glm::vec3(0.0f);
        return true;
    }
    // --- Нападение -------------------------------------------------------------------
    // Урон удара прямо сейчас: база + бонус за скорость (разгон/таран), не выше потолка.
    // Детёныш не бьёт.
    float compute_attack_damage() const;
    // Может ли лошадь ударить в этот момент (жива, не детёныш, кулдаун прошёл).
    bool can_attack() const;
    // Удар по цели с AABB [target_min, target_max]. Бьёт, если ближайшая точка бокса цели не
    // дальше Config::horse_attack_reach. При успехе запускает кулдаун и разворачивает лошадь к
    // цели. Ничего не применяет к самой цели — вернёт урон и импульс (см. Horse_Attack_Result).
    Horse_Attack_Result attack(const glm::vec3& target_min, const glm::vec3& target_max);
    // Удобная перегрузка для цели-точки (центр игрока и т.п.).
    Horse_Attack_Result attack(const glm::vec3& target_position);
    float get_attack_cooldown_remaining() const { return m_attack_cooldown * 0.05f; }
    // Удар, сделанный в последнем update() по добыче (паук). Забирается и сбрасывается.
    Horse_Attack_Result consume_attack() { Horse_Attack_Result r = m_pending_attack; m_pending_attack = {}; return r; }
    bool is_removable() const {
        return m_dying && !m_saddled && m_barding==Block_Types::Air && !m_pack_cargo && !leash && m_death_timer >= Config::horse_death_seconds;
    }

    const Mob& beacon_visual() const noexcept {return m_mob;}

private:
    std::optional<glm::vec3> m_lead_goal;
    Horse_AI m_ai;
    Mob m_mob;
    Mob_Nav::Agent m_navigation_agent;
    std::mt19937 m_rng;

    float m_yaw = 0.0f; // радианы; вперёд = (sin yaw, 0, cos yaw), как у Mob (модель смотрит в +Z)

    // Характеристики/состояние.
    float m_health = Config::horse_max_health;
    Status_Effects m_effects;
    float m_invulnerable_timer = 0.0f;
    unsigned m_attack_cooldown = 0;
    float m_hurt_flash_timer = 0.0f;
    glm::vec3 m_knockback{0.0f};
    Motion_Death m_motion_death;
    bool m_dying = false;
    float m_death_timer = 0.0f;
    // Also holds custody of an equipped item after any lethal source until
    // the owner has secured a drop; save_pets retains pending custody.
    Block_Types m_barding=Block_Types::Air;
    Equine::Kind m_equine_kind=Equine::Kind::Horse;
    uint8_t m_coat=0,m_jump_grade=0,m_attribute_profile=0;
    std::shared_ptr<Block_Entity> m_pack_cargo;
    glm::vec3 m_barding_before{};

    Breeding_State m_breeding;
    Block_Types m_last_food = Block_Types::Air;
    Block_Types m_parent_food_a = Block_Types::Air;
    Block_Types m_parent_food_b = Block_Types::Air;
    float m_seek_timer = 0.0f;
    Horse_Attack_Result m_pending_attack;
    glm::vec3 m_seek_target{0.0f};

    // Приручение.
    bool m_tamed = false;
    bool m_saddled=false;
    bool m_has_rider = false;
    bool m_throw_request = false;
    float m_taming_progress = 0.0f; // 0..1, пока игрок держится
    float m_taming_time = 0.0f;
    int m_taming_attempts = 0;
    glm::vec3 m_seat_shake{0.0f};

    // Физика.
    glm::vec3 m_ride_velocity{0.0f}; // горизонтальная скорость (XZ); общая и для ходьбы, и для езды
    float m_vertical_velocity = 0.0f;
    bool m_on_ground = false;
    Horse_Jump_Charge::State m_jump_charge;
    Mob_Fall::State m_fall;
    std::optional<float> m_rider_jump_origin; // only an admitted controlled takeoff
    Liquid_Physics::Breath m_breath;   // лошадь плавает; воздух тратится, пока голова под водой
    bool m_drifting = false;
    bool m_sprinting = false;   // бег: включается кликом Ctrl, держится, пока зажат W
    float m_yaw_rate = 0.0f;   // рад/сек, для наклона корпуса
    float m_roll = 0.0f;       // градусы, сглаженный наклон
    float m_hop_timer = 0.0f;
    bool m_nav_jump_requested = false;
    bool m_caravan_motion=false,m_caravan_route_seen=false;

    // Блуждание.
    glm::vec3 m_wander_target{0.0f};
    bool m_has_wander_target = false;
    Horse_State m_last_state = Horse_State::Idle;

    float rand01();
    float rand_range(float lo, float hi);
    bool collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager,bool require_resident=false) const;

    void update_perception(float dt, const Horse_Context& context);
    void update_free_motion(float dt, const Horse_Context& context, const Chunk_Manager& world, Mob_Nav::System* nav);
    void update_caravan_motion(float dt,const Horse_Context& context,const Chunk_Manager& world,Mob_Nav::System* nav);
    void update_taming_motion(float dt);
    void update_riding_motion(float dt, const Horse_Ride_Input& input,float caravan_cap=0.f);
    // Двигает по m_ride_velocity с коллизиями, гравитацией и прыжком через уступ в 1 блок.
    void integrate(float dt, const Chunk_Manager& chunk_manager,bool caravan_motion=false);
    void turn_towards(float target_yaw, float max_rate, float dt);
    void finish_taming();
    static const char* animation_name_for_state(Horse_State state);
};

#endif //OPTICRAFT_HORSE_H
