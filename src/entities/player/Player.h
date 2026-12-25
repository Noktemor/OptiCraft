#include "entities/effects/Critical_Hit.h"
//
// Created by noktemor on 11.02.2026.
//

#ifndef OPTICRAFT_PLAYER_H
#define OPTICRAFT_PLAYER_H


#include "entities/player/Peaceful_Recovery.h"
#include "utils/configs/Config_Physics.h"
#include "utils/profiling/Orgasm_Route.h"
#include "utils/configs/Config_Player.h"
#include <glm/glm.hpp>
#include "input/Input_Manager.h"
#include "world/chunks/Chunk_Manager.h"
#include "physics/Liquid_Physics.h"
#include "entities/effects/Status_Effects.h"
#include "entities/player/Absorption_Buffer.h"
#include "entities/player/Player_Vitals.h"

class Player {
private:
    Orgasm_Trace::Route m_test_route;
    glm::vec3 m_position;
    glm::vec3 m_velocity;
    glm::vec2 m_ground_motion{};
    glm::vec3 m_size; // Ширина, высота, глубина

    bool m_on_ground;
    float m_eye_height;

    // Физика
    float m_move_speed;
    float m_jump_force;
    float m_gravity;

    // Полёт
    bool m_is_flying = false;
    bool m_airfoil_equipped=false,m_airfoil_open=false;
    float m_airfoil_boost=0.f,m_airfoil_seconds=0.f;
    void update_airfoil(float dt,const Chunk_Manager& chunks);
    bool m_double_jump_flight = false; // двойной прыжок переключает полёт (только творческий режим)
    bool m_jump_was_down = false;      // Space был зажат в прошлом кадре — ловим фронт нажатия
    float m_jump_tap_timer = 0.0f;     // > 0: идёт окно, в котором второе нажатие даст полёт
    bool m_noclip = false;    // полёт сквозь блоки (третья ступень F1: режим наблюдателя)
    float m_fly_speed = Config::player_fly_speed;

    // Верховая езда: пока true, Player не двигает себя сам — позицию каждый кадр выставляет
    // лошадь (см. Mobs_Update::update_frame), физика/гравитация/падение отключены.
    bool m_is_riding = false;

    // Присед
    bool m_is_crouching = false;
    float m_standing_height;
    float m_standing_eye_height;

    // Здоровье
    int m_health;
    int m_max_health;
    Absorption_Buffer m_absorption;
    using Rescue_Hook=bool(*)(void*) noexcept;
    Rescue_Hook m_rescue_hook=nullptr;
    void* m_rescue_ctx=nullptr;

    // Голод (Survival). Модель как в Minecraft 1.8: еда (0..max) + насыщение + истощение,
    // см. константы в Config.h и update_hunger(). В Creative не тратится (m_hunger_enabled).
    int m_food_level = Config::player_max_food;
    Status_Effects m_effects;
    bool m_thorn_crown=false;
    float m_crown_sprint=0.f;
    float m_halo_sprint=0.f;
    bool m_sun_halo=false;
    bool m_moon_mantle=false;
    bool m_moon_amulet=false;
    void take_damage_impl(int amount,bool direct);
    float m_saturation = Config::player_initial_saturation;
    float m_exhaustion = 0.0f;
    float m_hunger_regen_timer = 0.0f;
    Peaceful_Recovery::State m_peaceful_recovery;
    float m_heal_fraction = 0.0f;   // дробная часть лечения от быстрого восстановления (HP целые)
    float m_starvation_timer = 0.0f;
    bool m_hunger_enabled = false;

    // Вода и воздух. m_breath — сколько воздуха осталось под водой; m_head_underwater — голова в
    // жидкости прямо сейчас (для HUD и для тонущих мобов). Урон среды (падение, утопление) включается
    // одним флагом m_fall_damage_enabled — он же означает "правила Survival".
    Liquid_Physics::Breath m_breath;
    bool m_head_underwater = false;
    bool m_in_liquid = false;
    bool m_attack_free_fall=false;
    void tick_breath(float delta_time, bool head_in_liquid,bool head_resident);

    // Импульс от инструментов (см. apply_impulse): горизонтальная скорость, которая затухает со временем.
    // Прибавляется к движению каждый кадр, останавливается о стену.
    glm::vec3 m_impulse{0.0f};
    glm::vec2 m_blast_motion{0.0f}; // transient, apart from tool and water travel

    // Падение (см. take_damage от удара о землю после update_crouch/движения по Y ниже).
    // "Было ли на земле в начале кадра" + наивысшая точка с начала падения — чтобы посчитать
    // дистанцию падения к моменту приземления. Урон применяется только если m_fall_damage_enabled
    // (включается извне для Survival — см. set_fall_damage_enabled).
    bool m_fall_damage_enabled = false;
    bool m_cactus_collision=false;
    float m_cactus_cooldown=0.f;
    int m_feather_falling_level = 0;
    int m_tide_tread_level = 0;
    int m_deep_breath_level = 0;
    float m_fall_start_height = 0.0f;
    bool m_amber_sliding = false;
    void apply_fall_damage(float scale);

    // Ввод
    Input_Manager::Move_Input m_pending_input;
    glm::vec3 m_view_forward;
    glm::vec3 m_view_right;

    bool collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const;
    // Полёт с коллизиями: движение по осям по очереди, упёрся — гасим скорость по этой оси.
    void move_flying_with_collision(float delta_time, const Chunk_Manager& chunk_manager);
    bool is_solid_block_at(const glm::vec3& world_pos, const Chunk_Manager& chunk_manager) const;
    // Пересекает ли AABB игрока [pmin,pmax] твёрдую часть блока в клетке (x,y,z): для кубов — весь блок,
    // для блоков формы — их боксы (см. Block_Shapes.h).
    bool block_hits_box(int x, int y, int z, const glm::vec3& pmin, const glm::vec3& pmax,
                        const Chunk_Manager& chunk_manager) const;

    bool would_fit_at_height(float height, const Chunk_Manager& chunk_manager) const;
    void update_crouch(const Chunk_Manager& chunk_manager);

public:
    Player();

    // Обновление
    void update(float delta_time, const Chunk_Manager& chunk_manager);
    bool cactus_pulse(float dt,const Chunk_Manager& chunks,bool enabled,bool sample_resting);
    void reset_cactus_contact(){m_cactus_collision=false;m_cactus_cooldown=0.f;}
    void set_movement_input(const Input_Manager::Move_Input& input,
                            const glm::vec3& view_forward,
                            const glm::vec3& view_right);

    // Полёт
    void toggle_flying() { set_flying(!m_is_flying); }
    // Выключение полёта снимает и noclip.
    void set_flying(bool flying) { close_airfoil(); m_is_flying = flying; m_velocity = glm::vec3(0.0f); m_ground_motion={};
        m_blast_motion={}; if (!flying) m_noclip = false; }
    bool is_flying() const { return m_is_flying; }
    bool is_gliding() const {return m_airfoil_open;}
    void set_airfoil_equipped(bool equipped){m_airfoil_equipped=equipped;if(!equipped)close_airfoil();}
    void close_airfoil(){m_airfoil_open=false;m_airfoil_boost=0.f;}
    bool boost_airfoil();
    int take_airfoil_wear(){const int wear=int(m_airfoil_seconds);m_airfoil_seconds-=float(wear);return wear;}
    // Noclip — полёт без коллизий; имеет смысл только вместе с полётом.
    void set_noclip(bool noclip) { m_noclip = noclip && m_is_flying; }
    bool is_noclip() const { return m_noclip; }
    // Творческий режим: два прыжка подряд (Space) переключают полёт. В выживании выключено.
    void set_double_jump_flight(bool enabled) { m_double_jump_flight = enabled; m_jump_tap_timer = 0.0f; }
    bool double_jump_flight() const { return m_double_jump_flight; }

    // Верховая езда
    bool is_riding() const { return m_is_riding; }
    void set_riding(bool riding) {
        close_airfoil();
        m_is_riding = riding;
        m_blast_motion={};
        m_velocity = glm::vec3(0.0f);
        m_fall_start_height = m_position.y; // падение с седла не считается
        m_on_ground = riding;
        m_is_flying = false;
    }

    // Присед
    bool is_crouching() const { return m_is_crouching; }

    // Здоровье
    int get_health() const { return m_health; }
    int get_max_health() const { return m_max_health; }
    bool is_alive() const { return m_health > 0; }
    // The explicit /kill path already bypasses rescue effects. Defer its
    // usual respawn if the destination has not been streamed and checked yet.
    void mark_explicit_death() noexcept { m_health=0; }
    void take_damage(int amount);
    void set_thorn_crown(bool equipped,bool pay_transition=true);
    bool wears_thorn_crown() const {return m_thorn_crown;}
    bool wears_sun_halo() const noexcept { return m_sun_halo; }
    bool wears_moon_mantle() const noexcept { return m_moon_mantle; }
    void set_celestial_equipment(bool sun_halo,bool moon_mantle,bool moon_amulet) noexcept;
    void set_lethal_damage_rescue(bool(*hook)(void*) noexcept,void* context) noexcept {
        m_rescue_hook=hook;m_rescue_ctx=context;
    }
    void tick_absorption() noexcept {m_absorption.tick();}
    void clear_consumable_effects() noexcept {m_effects.clear();m_absorption={};}
    unsigned absorption_health() const noexcept {return m_absorption.points;}
    uint32_t absorption_snapshot() const noexcept {return m_absorption.encode();}
    void restore_absorption(uint32_t value) noexcept {m_absorption=Absorption_Buffer::decode(value);}
    void heal(int amount);

    // Эффекты зелий (регенерация, скорость, сила прыжка). Тикают в update().
    Status_Effects& effects() { return m_effects; }
    const Status_Effects& effects() const { return m_effects; }

    // Голод. update_hunger зовётся каждый кадр из Game (только в Survival и пока игрок жив):
    // переводит истощение в потерю насыщения/еды, лечит при сытости и бьёт при полном голоде.
    void set_hunger_enabled(bool enabled) { m_hunger_enabled = enabled; }
    bool is_hunger_enabled() const { return m_hunger_enabled; }
    void update_hunger(float delta_time,int difficulty=1,bool natural_regeneration=true);
    // Истощение копится от действий (ходьба, прыжок, добыча, удар...). В Creative игнорируется.
    void add_exhaustion(float amount);
    int get_food_level() const { return m_food_level; }
    int get_max_food() const { return Config::player_max_food; }
    float get_saturation() const { return m_saturation; }
    Player_Vitals::State vitals_snapshot() const noexcept {
        return {m_health,m_food_level,m_saturation,m_exhaustion,m_hunger_regen_timer,m_heal_fraction,m_starvation_timer,m_breath.air,m_breath.drown_timer};
    }
    bool restore_vitals(const Player_Vitals::State& s) noexcept {
        if(!Player_Vitals::valid(s)||s.health>m_max_health)return false;
        m_health=s.health;m_food_level=s.food;m_saturation=s.saturation;m_exhaustion=s.exhaustion;
        m_hunger_regen_timer=s.regen_timer;m_heal_fraction=s.heal_fraction;m_starvation_timer=s.starvation_timer;
        m_breath.air=s.air;m_breath.drown_timer=s.drown_timer;m_peaceful_recovery.reset();
        return true;
    }
    // Есть только пока не сыт (как в Minecraft): при полной еде ПКМ с едой ничего не делает.
    bool can_eat() const { return m_food_level < Config::player_max_food; }
    // Съеденный предмет: +очки еды (до максимума) и +насыщение (не выше текущей еды).
    bool eat_item(Block_Types type,int food_points,float saturation);
    void eat(int food_points, float saturation);

    // Урон от падения (Survival) — вкл/выкл извне в зависимости от текущего режима игры.
    void set_fall_damage_enabled(bool enabled) { m_fall_damage_enabled = enabled; }
    void set_deep_breath_level(int level) { m_deep_breath_level = level; }
    void set_tide_tread_level(int level) noexcept { m_tide_tread_level=level; }
    void set_feather_falling_level(int level) { m_feather_falling_level = level < 0 ? 0 : (level > 4 ? 4 : level); }
    // Сбрасывает отсчёт высоты падения к текущей позиции — вызывать при включении Survival,
    // чтобы не получить урон за падение, случившееся ещё в Creative/полёте.
    void reset_fall_tracking() { m_fall_start_height = m_position.y; }
    // Гасит текущую скорость — нужно после телепорта, чтобы игрок не "долетел" со старым импульсом.
    void reset_velocity() { close_airfoil(); m_velocity = glm::vec3(0.0f); m_ground_motion={}; m_impulse = glm::vec3(0.0f); m_blast_motion={}; }

    // Импульс от инструмента: direction — направление (нормализуется), speed — блоков/с.
    // Горизонталь уходит в m_impulse и затухает; вертикаль даётся сразу скоростью прыжка.
    void apply_impulse(const glm::vec3& direction, float speed);
    // Bounded short game blast, using the same movement and collision owner.
    // Returns the admitted velocity delta (zero when the player cannot receive it).
    glm::vec3 apply_blast_motion(glm::vec3) noexcept;
    // Горизонтальная скорость тела (включая импульс и течение) — от неё зависит урон удара.
    const glm::vec3& get_velocity() const { return m_velocity; }
    float get_horizontal_speed() const { return glm::length(glm::vec2(m_velocity.x, m_velocity.z)); }

    // Воздух (Survival): сколько секунд осталось и голова ли под водой (для HUD).
    float get_air() const { return m_breath.air; }
    float get_max_air() const { return Config::breath_max_seconds; }
    bool is_head_underwater() const { return m_head_underwater; }
    // Тело в жидкости (центр) — для HUD и физики.
    bool is_in_liquid() const { return m_in_liquid; }
    bool falling_for_critical_hit() const noexcept {
        return Critical_Hit::descent(m_on_ground,m_attack_free_fall&&!m_is_flying&&!m_airfoil_open&&!m_is_riding,
                                    m_velocity.y,m_fall_start_height-m_position.y);
    }

    // Смерть: полное восстановление здоровья и телепорт в заданную точку (точка спавна мира).
    void respawn(const glm::vec3& position);

    // Коллизии (упрощённые)
    bool check_collision(const glm::vec3& new_pos, const Chunk_Manager& chunk_manager) const;
    bool intersects_block_aabb(int block_x, int block_y, int block_z) const;

    // Геттеры/Сеттеры
    const glm::vec3& get_position() const { return m_position; }
    void set_position(const glm::vec3& pos) { m_position = pos; m_cactus_collision=false; m_ground_motion={}; }
    float get_eye_height() const { return m_eye_height; }
    float get_height() const { return m_size.y; }
    bool is_on_ground() const { return m_on_ground; }
};

#endif //OPTICRAFT_PLAYER_H
