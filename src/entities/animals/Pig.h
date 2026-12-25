//
// Pig — свинья в мире: склеивает визуал (Mob — модель/анимации/рендер) и
// поведение (Pig_AI — состояния голод/сон/счастье). Плюс простое блуждание
// по XZ, когда Pig_AI переходит в Walking.
//
// Гравитация и коллизии: свинья держит собственную вертикальную скорость и
// падает/стоит на блоках так же, как игрок (см. Player::update), но упрощённо —
// без прыжков, крауча и урона от падения. Chunk_Manager передаётся в update()
// как указатель (а не хранится внутри), потому что живёт дольше Pig и его
// проще прокинуть из Game::update_gameplay, где он уже есть под рукой.
//
#ifndef OPTICRAFT_PIG_H
#define OPTICRAFT_PIG_H

#include "mobs/Animal_Lead.h"
#include "utils/configs/Config_Mobs.h"
#include <glm/glm.hpp>
#include "mobs/Death_Admission.h"
#include "mobs/Motion_Death.h"
#include "entities/effects/Status_Effects.h"
#include <memory>
#include <random>
#include "entities/animals/Pig_Ride.h"
#include "entities/animals/Pig_Boost.h"
#include "entities/animals/ai/Pig_AI.h"
#include "mobs/Mob.h"
#include "mobs/navigation/Navigation_System.h"
#include "entities/animals/Breeding.h"
#include "physics/Liquid_Physics.h"
#include "physics/Mob_Fall_Landing.h"
#include "world/blocks/Block_Types.h"
class Chunk_Manager;

class Pig {
public:
    // spawn_position — точка появления; name — только для логов Pig_AI ("Хрюша №3" и т.п.).
    std::string custom_name; // пусто, пока не применена бирка
    Pig(std::string name, const glm::vec3& spawn_position);

    // Грузит (или берёт из общего кэша Mob) модель по пути — см. Mob::load.
    bool load_model(const std::string& glb_path);

    void update(float delta_time, const Chunk_Manager& chunk_manager, Mob_Nav::System* nav = nullptr,
                const Pig_Ride::Input& ride = {},bool defer_motion_death=false);
    bool saddled() const noexcept { return m_saddled; }
    void set_saddled(bool value) noexcept;
    glm::vec3 get_seat_position() const noexcept { return Pig_Ride::seat_at(get_position()); }
    bool rider_clear_at(glm::vec3 pig_feet,const Chunk_Manager& chunks) const;
    bool ride_boost_active()const noexcept {return m_ride_boost.active();}
    bool ready_ride_boost(const Chunk_Manager&) const;
    bool start_ride_boost() noexcept {return m_ride_boost.start();}
    void stop_ride_boost() noexcept {m_ride_boost.cancel();}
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
    const Pig_AI& get_ai() const { return m_ai; }

    // --- Бой -------------------------------------------------------------------------
    // Хитбокс (AABB) для попадания лучом из глаз игрока — те же габариты, что и у коллизии.
    glm::vec3 get_hitbox_min() const;
    glm::vec3 get_hitbox_max() const;
    void compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const;
    Mob_Hit_Result raycast_body_part(const glm::vec3& eye, const glm::vec3& direction, float reach) const {
        return m_mob.raycast_body_part(eye, direction, reach);
    }

    // Наносит урон и отбрасывает свинью от attacker_position; после удара она убегает
    // (Config::pig_panic_seconds). Возвращает true, если ЭТИМ ударом свинья умерла.
    // Повторный удар в пределах Config::pig_invulnerable_seconds игнорируется.
    bool take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission = {});
    // Урон среды (утопление): без отбрасывания. Возвращает true, если умер.
    bool take_drowning_damage(float amount,Death_Admission admission={});
    void restore_wild(float hp,float yaw,const Breeding_State& b){m_health=std::clamp(hp,.01f,Config::pig_max_health);m_breeding=b;m_mob.set_scale(b.size_factor());m_mob.set_yaw_degrees(yaw);}
    float wild_yaw()const{return m_mob.get_yaw_degrees();}
    float get_health() const { return m_health; }
    void heal_potion(int hp) noexcept {if(hp>0&&!is_dying())m_health=std::min(float(Config::pig_max_health),m_health+float(hp));}
    Status_Effects& effects() { return m_effects; }
    const Status_Effects& effects() const { return m_effects; }
    float take_motion_death() noexcept{return m_motion_death.take();}
    bool is_dying() const { return m_dying; }
    // Мгновенная смерть без дропа и без учёта неуязвимости (команда /killall).
    // Возвращает true, если свинья была жива.
    bool kill() {
        if (m_dying) return false;
        m_health = 0.0f;
        m_ride_boost.cancel();
        m_dying = true;
        m_death_timer = 0.0f;
        m_knockback = glm::vec3(0.0f);
        return true;
    }
    // --- Размножение -------------------------------------------------------------------
    static bool accepts_food(Block_Types item) { return item == Block_Types::Carrot || item == Block_Types::Potato || item == Block_Types::Beetroot; }
    Breeding_State& breeding() { return m_breeding; }
    const Breeding_State& breeding() const { return m_breeding; }
    bool is_baby() const { return m_breeding.is_baby(); }
    std::optional<glm::ivec3> take_farmland_impact() noexcept {return m_fall.take_farmland();}
    // Идти к точке (партнёру) — вызывается каждый кадр, пока ищет пару.
    void seek_towards(const glm::vec3& target);
    Animal_Lead::State leash;
    void lead_goal(std::optional<glm::vec3> goal) {
        m_lead_goal=goal;
        if(goal&&Animal_Lead::pull(get_position(),*goal))seek_towards(*goal);
    }
    bool is_panicking() const { return m_panic_timer > 0.0f; }
    // Non-damaging social response; every nearby peaceful species hears the alarm.
    void on_nearby_threat(const glm::vec3& attacker, bool witnessed_kill);

    // Анимация смерти доиграна — свинью можно удалять из мира.
    bool is_removable() const { return m_dying && m_death_timer >= Config::pig_death_seconds; }

    const Mob& beacon_visual() const noexcept {return m_mob;}

private:
    Pig_AI m_ai;
    Mob m_mob;
    uint64_t m_boat_id=0;
    bool m_saddled=false,m_was_mounted=false;
    Pig_Boost::Pulse m_ride_boost;
    std::unique_ptr<Mob> m_saddle_visual;
    int m_saddle_body_joint=-1;
    Mob_Nav::Agent m_navigation_agent;
    std::mt19937 m_rng;

    // Здоровье и реакция на удары.
    float m_health = Config::pig_max_health;
    Status_Effects m_effects;
    float m_invulnerable_timer = 0.0f;
    float m_hurt_flash_timer = 0.0f;   // красная вспышка после удара
    float m_panic_timer = 0.0f;        // > 0 — убегает по m_walk_direction с повышенной скоростью
    glm::vec3 m_knockback{0.0f};       // горизонтальная скорость отбрасывания, затухает сама
    Motion_Death m_motion_death;
    bool m_dying = false;
    float m_death_timer = 0.0f;
    Breeding_State m_breeding;
    float m_seek_timer = 0.0f;
    std::optional<glm::vec3> m_lead_goal;
    glm::vec3 m_seek_target{0.0f};
    glm::vec3 m_panic_target{0.0f};
    glm::vec3 m_wander_target{0.0f};
    glm::vec3 m_seek_dir{0.0f};

    // Направление блуждания (единичный вектор по XZ), перевыбирается каждый
    // раз при входе в Pig_State::Walking.
    glm::vec3 m_walk_direction{1.0f, 0.0f, 0.0f};
    Pig_State m_last_applied_state = Pig_State::Idle; // чтобы play_animation/новое направление не дёргались каждый кадр

    // Вертикальная скорость свободного падения; сбрасывается в 0, как только
    // свинья касается земли — так же, как у игрока (Player::m_velocity.y).
    float m_vertical_velocity = 0.0f;
    bool m_on_ground = false;
    Mob_Fall::State m_fall;
    Liquid_Physics::Breath m_breath;   // свинья плавает (всплывает), воздух тратится под водой

    // Возвращает имя анимационного клипа для состояния ИИ — используется,
    // только если модель реально содержит клип с таким именем (см.
    // Mob::has_animation). Конвенция именования — как в README: "Idle",
    // "Walk", "Eat", "Sleep", "Happy" (Action'ы в Blender).
    static const char* animation_name_for_state(Pig_State state);

    void pick_new_walk_direction();

    // AABB-проверка занятости позиции твёрдым блоком — тот же принцип, что и
    // Player::collides_at, но с габаритами свиньи (Config::pig_width/pig_height).
    bool collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const;
};

#endif //OPTICRAFT_PIG_H
