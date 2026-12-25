//
// Passive_Animal — пассивное животное, которое блуждает, пугается ударов и размножается.
// Сейчас это корова и овца: поведение у них одно, отличаются модель и числа (см. passive_stats()).
// Чтобы добавить ещё одно пассивное животное — добавить значение в Passive_Kind и строку в таблицу
// в Passive_Animal.cpp, без копирования логики.
//
// Модель грузится из assets/mobs/<model>.glb (см. passive_stats). Если модели нет — load_model()
// возвращает false, и Mobs_Update не спавнит этот вид (с паузой, чтобы не спамить лог).
//
#ifndef OPTICRAFT_PASSIVE_ANIMAL_H
#define OPTICRAFT_PASSIVE_ANIMAL_H

#include "mobs/Animal_Lead.h"
#include <glm/glm.hpp>
#include "mobs/Death_Admission.h"
#include "mobs/Motion_Death.h"
#include "entities/effects/Status_Effects.h"
#include <random>
#include <string>
#include "entities/animals/Breeding.h"
#include "entities/animals/Sheep_Fleece.h"
#include "entities/animals/Sheep_Grazing.h"
#include "mobs/Mob.h"
#include "mobs/navigation/Navigation_System.h"
#include "physics/Liquid_Physics.h"
#include "physics/Mob_Fall_Landing.h"
#include "world/blocks/Block_Types.h"

class Chunk_Manager;

#include "entities/animals/Passive_Kind.h"

// Числа одного вида. Берутся из Config в passive_stats(); здесь только форма данных.
struct Passive_Stats {
    const char* label;          // для логов и имён ("Cow", "Sheep")
    const char* model_path;     // путь к .glb
    int min_count;              // сколько держать рядом с игроком
    float spawn_radius_min;
    float spawn_radius_max;
    float walk_speed;
    float width;
    float height;
    float max_health;
    float panic_seconds;
    float panic_speed;          // «бег» — убегает после удара с этой скоростью
    float invulnerable_seconds;
    float death_seconds;
    float respawn_delay;
    Block_Types food;           // чем кормить (размножение)
    Block_Types drop_item;      // что выпадает при убийстве (Air — ничего)
    int drop_min;
    int drop_max;
    bool can_swim;              // плавает (всплывает) или тонет — см. Liquid_Physics
};

const Passive_Stats& passive_stats(Passive_Kind kind);

class Passive_Animal {
public:
    std::string custom_name; // пусто, пока не применена бирка
    Passive_Animal(Passive_Kind kind, std::string name, const glm::vec3& spawn_position);

    Passive_Kind kind() const { return m_kind; }
    uint64_t raid_id() const noexcept {return m_raid_id;}
    void set_raid_id(uint64_t id) noexcept {m_raid_id=m_kind==Passive_Kind::Chicken?id:0;}
    bool bird_carried() const noexcept{return m_bird_carried;}
    void place_raid_bird(glm::vec3 feet,float yaw,bool walking);
    void set_bird_carried(bool carried) noexcept;
    const Passive_Stats& stats() const { return passive_stats(m_kind); }

    bool load_model();
    void update(float delta_time, const Chunk_Manager& chunk_manager, Mob_Nav::System* nav = nullptr,bool defer_motion_death=false);
    void render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const;

    const glm::vec3& get_position() const { return m_mob.get_position(); }
    uint64_t boat_id()const noexcept{return m_boat_id;}
    bool seat_in_boat(uint64_t id,glm::vec3 feet,float yaw,bool rail_cart=false)noexcept;
    void leave_boat(glm::vec3 feet)noexcept;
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

    glm::vec3 get_hitbox_min() const;
    glm::vec3 get_hitbox_max() const;
    void compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const;
    Mob_Hit_Result raycast_body_part(const glm::vec3& eye, const glm::vec3& direction, float reach) const {
        return m_mob.raycast_body_part(eye, direction, reach);
    }
    bool take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission = {});
    // Урон среды (утопление): без отбрасывания. Возвращает true, если умер.
    bool take_drowning_damage(float amount,Death_Admission admission={});
    float take_motion_death() noexcept{return m_motion_death.take();}
    bool is_dying() const { return m_dying; }
    void restore_wild(float hp,float yaw,const Breeding_State& b,bool wool,float wool_time,float egg_time,uint8_t fleece_color=0){m_health=std::clamp(hp,.01f,stats().max_health);m_breeding=b;m_has_wool=wool;m_wool_regrow_seconds=wool_time;m_fleece_color=fleece_color;m_egg_timer=egg_time;m_mob.set_scale(b.size_factor());m_mob.set_yaw_degrees(yaw);}
    float wild_yaw()const{return m_mob.get_yaw_degrees();}
    float wool_time()const{return m_wool_regrow_seconds;} float egg_time()const{return m_egg_timer;}
    float get_health() const { return m_health; }
    void heal_potion(int hp) noexcept {if(hp>0&&!is_dying())m_health=std::min(float(stats().max_health),m_health+float(hp));}
    Status_Effects& effects() { return m_effects; }
    const Status_Effects& effects() const { return m_effects; }
    bool is_panicking() const { return m_panic_timer > 0.0f; }
    bool kill() {
        if (m_dying) return false;
        m_health = 0.0f; m_dying = true; m_death_timer = 0.0f; m_knockback = glm::vec3(0.0f);
        return true;
    }
    bool is_removable() const { return m_dying && m_death_timer >= stats().death_seconds; }

    bool accepts_food(Block_Types item) const { return !m_bird_carried && item == stats().food; }
    Breeding_State& breeding() { return m_breeding; }
    const Breeding_State& breeding() const { return m_breeding; }
    bool is_baby() const { return m_breeding.is_baby(); }
    std::optional<glm::ivec3> take_farmland_impact() noexcept {return m_fall.take_farmland();}
    bool has_wool() const { return m_kind == Passive_Kind::Sheep && m_has_wool; }
    uint8_t fleece_color() const noexcept {return m_fleece_color;}
    // Choose once before asset admission. Restored and bred sheep preserve
    // their explicit pigment instead of rolling again.
    bool set_initial_fleece(uint8_t c) noexcept {
        if(m_kind!=Passive_Kind::Sheep||m_mob.is_loaded()||c>=Sheep_Fleece::count)return false;
        m_fleece_color=c;return true;
    }
    Block_Types fleece_item() const noexcept {return Sheep_Fleece::wool(m_fleece_color);}
    bool dye_fleece(uint8_t palette);
    // The palette survives shearing and grazing. This mutates the world
    // only after the parallel read-only passive movement phase completes.
    bool shear();
    bool tick_grazing(float dt,Chunk_Manager& chunks,bool alter_terrain=true);
    bool egg_ready() const { return !m_bird_carried && m_kind==Passive_Kind::Chicken && !m_dying && !m_breeding.is_baby() && m_egg_timer<=0.f; }
    void commit_egg() { m_egg_timer=std::uniform_real_distribution<float>(300.f,600.f)(m_rng); }
    void seek_towards(const glm::vec3& target);
    Animal_Lead::State leash;
    void lead_goal(std::optional<glm::vec3> goal) {
        m_lead_goal=goal;
        if(goal&&Animal_Lead::pull(get_position(),*goal))seek_towards(*goal);
    }
    void on_nearby_threat(const glm::vec3& attacker, bool witnessed_kill);

    const Mob& beacon_visual() const noexcept {return m_mob;}

private:
    Passive_Kind m_kind;
    uint64_t m_raid_id=0;
    bool m_bird_carried=false;
    std::string m_name;
    Mob m_mob;
    uint64_t m_boat_id=0;
    Mob_Nav::Agent m_navigation_agent;
    std::mt19937 m_rng;
    Breeding_State m_breeding;

    float m_egg_timer = 360.f;
    bool m_has_wool = true;
    uint8_t m_fleece_color=0;
    float m_wool_regrow_seconds = 0.0f;
    float m_graze_remaining=0.f,m_graze_retry=0.f;
    std::optional<Sheep_Grazing::Plan> m_graze_plan;
    bool m_graze_bitten=false;
    int m_graze_head=-1;
    void clear_grazing() noexcept;
    void grazing_pose(float amount) noexcept;
    float m_health;
    Status_Effects m_effects;
    float m_invulnerable_timer = 0.0f;
    float m_hurt_flash_timer = 0.0f;
    float m_panic_timer = 0.0f;
    glm::vec3 m_knockback{0.0f};
    Motion_Death m_motion_death;
    bool m_dying = false;
    float m_death_timer = 0.0f;

    // Блуждание: стоит / идёт по m_walk_direction, пока не истечёт таймер состояния.
    bool m_walking = false;
    float m_state_timer = 2.0f;
    glm::vec3 m_walk_direction{1.0f, 0.0f, 0.0f};
    float m_seek_timer = 0.0f;
    std::optional<glm::vec3> m_lead_goal;
    glm::vec3 m_seek_target{0.0f};
    glm::vec3 m_panic_target{0.0f};
    glm::vec3 m_wander_target{0.0f};
    glm::vec3 m_seek_dir{0.0f};

    float m_vertical_velocity = 0.0f;
    bool m_on_ground = false;
    Mob_Fall::State m_fall;
    Liquid_Physics::Breath m_breath;

    void set_walking(bool walking);
    bool collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const;
};

#endif //OPTICRAFT_PASSIVE_ANIMAL_H