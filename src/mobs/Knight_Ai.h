#ifndef OPTICRAFT_KNIGHT_AI_H
#define OPTICRAFT_KNIGHT_AI_H

#include "mobs/Player_Armor_View.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <optional>
#include <glm/glm.hpp>
#include "mobs/Death_Admission.h"
#include "mobs/Mob.h"
#include "mobs/Knight_Adaptive_Tactics.h"
#include "mobs/Boss_State_Save.h"
#include "mobs/Knight_Combat_Planner.h"
#include "mobs/Knight_Visual_Fit.h"
#include "mobs/Boss_Wave_Effect.h"
#include "mobs/Knight_Gaze.h"
#include "mobs/Knight_Death_Sequence.h"
#include "entities/effects/Status_Effects.h"

class Chunk_Manager;
class Shader;

// Данные игрока, необходимые рыцарю. Не зависит от Player напрямую.
struct Knight_Player_View {
    glm::vec3 position{0.0f};       // ноги игрока
    glm::vec3 velocity{0.0f};       // скорость игрока для прогнозирования
    glm::vec3 forward{0.0f, 0.0f, -1.0f};
    float eye_height = 1.62f;
    float body_height = 1.8f;
    bool alive = true;
    float visibility_factor = 1.f;
    Player_Armor_View armor{};
};

struct Knight_Tick_Result {
    int player_damage = 0;
    std::optional<glm::vec3> contact_source; // положение рукояти в момент контакта
};

// Каталог приёмов. Count служит верхней границей при переборе кандидатов в choose_attack().
enum class Knight_Attack : uint8_t {
    None = 0,
    Swipe,
    Double_Swipe,
    Ground_Slam,
    Charge,
    Leap_Strike,
    Shockwave,
    Spin_Attack,
    Rage_Strike,
    Count
};

// Состояния конечного автомата босса. Windup/Attacking/Recovery разделены,
// чтобы у игрока было читаемое окно предупреждения и возможность уклониться.
enum class Knight_State : uint8_t {
    Dormant,
    Chase,
    Windup,
    Attacking,
    Jumping,
    Recovery,
    Returning,
    Dead
};

// Долговременные стратегии, которые рыцарь распознаёт по повторяющимся
// манёврам/действиям. Это не описание того, что игрок делает в данный кадр.
enum class Knight_Player_Pattern : uint8_t {
    None = 0,
    Rear_Flank,
    Orbit_Left,
    Orbit_Right,
    Kiting,
    Repeated_Jump,
    Melee_Spam,
    Straight_Rush,
    Count
};

// Полноценный босс-рыцарь. Модель обязательна: assets/mobs/knight.glb.
// Размер арены: 5x5 чанков x 3 чанка высотой (32 блока на чанк).
class Knight_Ai {
public:
    static constexpr const char* MODEL_PATH = "assets/mobs/knight.glb";
    static constexpr float VISUAL_HEIGHT = 7.0f;
    static constexpr float BODY_HALF_X = 1.75f;
    static constexpr float BODY_HALF_Z = 0.86f;
    static constexpr float BODY_HEIGHT = VISUAL_HEIGHT;
    static constexpr float CHUNK_SIZE = 32.0f;
    static constexpr float ARENA_WIDTH = 5.0f * CHUNK_SIZE;
    static constexpr float ARENA_HEIGHT = 3.0f * CHUNK_SIZE;
    static constexpr float MAX_HEALTH = 1200.0f;

    Knight_Ai(std::string name, const glm::vec3& spawn_position);

    bool load_model();
    void face_towards(const glm::vec3& target);
    Knight_Tick_Result update(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks, Mob_Nav::System* navigation = nullptr);
    void render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient) const;

    bool take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission = {});
    // Вызывается только после реально зарегистрированного попадания игрока.
    void observe_player_hit(const glm::vec3& attacker_position);
    bool kill();
    Status_Effects& effects(){return m_effects;}
    const Status_Effects& effects() const{return m_effects;}
    void apply_effect(Status_Effect effect, float duration, int amplifier) { m_effects.apply(effect, duration, amplifier); }

    Boss_State_Save::Knight_Record persistent_state() const;
    bool restore_state(const Boss_State_Save::Knight_Record&);
    const std::string& name() const { return m_name; }
    bool equip(Mob_Equipment_Slot slot, const Item_Stack& item) { return m_model.equip(slot, item); }
    const Mob_Equipment* equipment() const { return m_model.equipment(); }
    const glm::vec3& get_position() const { return m_position; }
    float get_health() const { return m_health; }
    void heal_potion(int hp) noexcept {if(hp>0&&!is_dying())m_health=std::min(float(MAX_HEALTH),m_health+float(hp));}
    float get_health_percent() const { return m_health / MAX_HEALTH; }
    int get_phase() const { return m_phase; }
    Knight_State get_state() const { return m_state; }
    Knight_Attack get_current_attack() const { return m_current_attack; }
    Knight_Player_Pattern get_learned_pattern() const { return m_learned_pattern; }
    float get_learning_confidence() const { return m_learning_confidence; }
    float get_pattern_evidence() const;
    int learned_dodge_events() const { return m_tactics.dodge_events(); }
    Knight_Attack planned_followup() const { return m_planned_followup; }
    unsigned tactical_observations() const { return m_planner.observations(); }
    Knight_Attack last_completed_attack() const { return static_cast<Knight_Attack>(m_previous_completed); }
    bool last_attack_connected() const { return m_previous_connected; }
    const std::optional<Player_Armor_View>& visible_armor() const {return m_visible_armor;}
    bool sealed_challenge() const noexcept { return m_sealed_challenge; }
    bool is_dying() const { return m_dying; }
    bool is_removable() const { return m_dying && m_death_sequence.finished(); }

    void compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const;
    Mob_Hit_Result raycast_body_part(const glm::vec3& eye, const glm::vec3& direction, float reach) const {
        return m_model.raycast_body_part(eye, direction, reach);
    }

    const Mob& beacon_visual() const noexcept {return m_model;}

private:
    friend struct Knight_Combat_Replay;
    struct Arena {
        glm::vec3 center{0.0f};
        float floor_y = 0.0f;
        float half_x = ARENA_WIDTH * 0.5f;
        float half_z = ARENA_WIDTH * 0.5f;
        float corner_cut = 18.0f;

        bool contains(const glm::vec3& p, float margin = 0.0f) const;
        glm::vec3 clamp(const glm::vec3& p, float margin = 0.0f) const;
    };

    // Представление и базовое состояние существа.
    std::string m_name;
    Mob m_model;
    std::array<std::shared_ptr<Mob_Model>,3> m_phase_models;
    std::array<Knight_Visual_Fit::Fit,3> m_phase_visual_fit{};
    size_t phase_model_index() const noexcept;
    void sync_visual_position() noexcept;
    std::array<int,4> m_cloth_joints{-1,-1,-1,-1};
    float m_cloth_time=0.f, m_cloth_pitch=0.f, m_cloth_velocity=0.f;
    void select_phase_model() noexcept;
    void step_cloth(float dt,float speed);
    static constexpr std::size_t gaze_slot=4;
    std::array<int,2> m_gaze_joints{-1,-1}; // шея и голова
    Knight_Gaze::Angles m_gaze_angles;
    glm::vec3 m_gaze_target{0.f};
    float m_gaze_hold=0.f;
    float m_gaze_weight=0.f;
    void update_gaze(float dt,const Knight_Player_View& player,const Chunk_Manager& chunks);
    void reset_gaze();
    Mob_Nav::Agent m_navigation_agent;
    Mob_Nav::System* m_navigation_system = nullptr;
    Status_Effects m_effects;
    std::optional<Player_Armor_View> m_visible_armor;
    Arena m_arena;
    glm::vec3 m_position{0.0f};
    glm::vec3 m_velocity{0.0f};
    glm::vec3 m_last_seen_position{0.0f};
    glm::vec3 m_attack_aim{0.0f};
    glm::vec3 m_charge_direction{0.f,0.f,1.f};
    float m_yaw = 0.0f;
    float m_health = MAX_HEALTH;
    float m_hurt_timer = 0.0f;
    Knight_Death_Sequence m_death_sequence;
    // m_state_timer используется локально текущим состоянием (windup, active, recovery).
    // cooldown — отдельная блокировка повторного выбора атаки после завершения приёма.
    float m_state_timer = 0.0f;
    unsigned m_attack_cooldown = 0;
    float m_jump_prepare = 0.f;
    float m_jump_age = 0.f;
    glm::vec3 m_jump_launch_velocity{0.f};
    glm::vec3 m_jump_aim{0.f};
    glm::vec3 m_step_direction{0.f};
    float m_step_remaining = 0.f;
    glm::vec3 m_step_approach_direction{0.f};
    float m_step_approach_time = 0.f;
    float m_walk_stall = 0.f;
    float m_step_speed = 0.f;
    glm::vec3 m_ledge_departure{0.f};
    float m_ledge_departure_y = 0.f;
    float m_ledge_return_guard = 0.f;
    float m_lost_target_timer = 0.0f;
    float m_clock = 0.0f;
    int m_phase = 1;
    Knight_State m_state = Knight_State::Dormant;
    Knight_Attack m_current_attack = Knight_Attack::None;
    bool m_has_target = false;
    bool m_grounded = true;
    // Одноразовые флаги окон попадания: один приём может нанести урон один, два или три раза.
    bool m_hit_primary = false;
    bool m_hit_secondary = false;
    bool m_hit_tertiary = false;
    bool m_pending_leap_impact = false;
    int m_axe_joint = -1;
    unsigned m_axe_hit_windows = 0;
    float m_axe_sample_until = -1.f;
    glm::vec3 m_previous_target_feet{0.f};
    bool m_previous_target_valid = false;
    Boss_Wave_Effect m_ground_wave;
    void update_charge(float dt, const Knight_Player_View& player,
                       const Chunk_Manager& chunks, Knight_Tick_Result& result);
    void resolve_axe_swing(float dt,float clip_begin,glm::vec3 old_position,
                           const glm::vec3& previous_visual_position,
                           float previous_yaw, const Knight_Player_View& player,
                           const Chunk_Manager& chunks, Knight_Tick_Result& result);
    void resolve_ground_wave(float dt,glm::vec3 old_position,float previous_yaw,
                             const Knight_Player_View& player,const Chunk_Manager& chunks,Knight_Tick_Result& result);
    bool m_dying = false;
    friend class Mobs_Update;
    bool m_sealed_challenge=false;
    std::string m_current_animation;

    // Долговременная память. Evidence растёт только после завершённого
    // поведенческого эпизода, а не каждый кадр нахождения игрока с одной стороны.
    static constexpr std::size_t PATTERN_COUNT = static_cast<std::size_t>(Knight_Player_Pattern::Count);
    std::array<float, PATTERN_COUNT> m_pattern_evidence{};
    Knight_Player_Pattern m_learned_pattern = Knight_Player_Pattern::None;
    Knight_Player_Pattern m_candidate_pattern = Knight_Player_Pattern::None;
    float m_learning_confidence = 0.0f;
    int m_learned_flank_direction = 0;
    float m_learning_timer = 0.0f;
    float m_episode_cooldown = 0.0f;
    float m_candidate_duration = 0.0f;
    float m_candidate_gap_time = 0.0f;
    float m_candidate_angular_travel = 0.0f;
    float m_candidate_distance_travel = 0.0f;
    int m_candidate_direction = 0;
    bool m_previous_player_airborne = false;
    float m_jump_pattern_window = 0.0f;
    int m_jump_pattern_events = 0;
    float m_player_hit_event_cooldown = 0.0f;
    Knight_Adaptive_Tactics m_tactics;
    float m_feint_remaining = 0.0f;
    bool m_attack_connected = false;
    uint32_t m_attack_sequence = 0;
    Knight_Attack m_planned_followup = Knight_Attack::None;
    Knight_Planning::Model m_planner;
    Knight_Planning::Observation m_observation{}, m_attack_start{};
    bool m_observation_visible = false;
    bool m_previous_connected = false;
    int m_previous_completed = 0;
    float m_dealt = 0.f, m_received = 0.f;
    float m_model_decay_timer = 0.f;
    void finish_tactical_attack();

    // Габарит тела используется и коллизией перемещения, и внешней системой hitbox.
    static constexpr float GRAVITY = 38.0f;

    // Восприятие и физические проверки мира.
    bool has_line_of_sight_at(const Knight_Player_View& player,const Chunk_Manager& chunks,
                              glm::vec3 observer) const;
    bool can_see_player_at(const Knight_Player_View& player,const Chunk_Manager& chunks,
                           glm::vec3 observer,float yaw) const;
    bool facing_player_at(glm::vec3 target,glm::vec3 observer,float yaw) const;
    bool can_see_player(const Knight_Player_View& player, const Chunk_Manager& chunks) const;
    bool can_occupy(const glm::vec3& feet_position,const Chunk_Manager& chunks,bool require_resident=false) const;
    std::optional<float> terrain_support(const glm::vec3& feet, float low, float high,
                                         const Chunk_Manager& chunks) const;
    bool has_ground_below(const glm::vec3& feet_position, const Chunk_Manager& chunks) const;
    void integrate_vertical(float dt, const Chunk_Manager& chunks);
    void update_foot_support(float dt, glm::vec3 previous_position, const Chunk_Manager& chunks);
    // Обучение: evidence накапливается только за распознанные эпизоды, а не за каждый кадр.
    void update_learning(const Knight_Player_View& player, float dt);
    void record_pattern_episode(Knight_Player_Pattern pattern, int direction = 0);
    void refresh_learned_pattern();
    void reset_pattern_candidate();
    glm::vec3 predict_player(const Knight_Player_View& player, float seconds) const;
    void rotate_towards(const glm::vec3& target, float dt, float multiplier = 1.0f);
    bool facing_player(const Knight_Player_View& player) const;
    void set_animation(const char* name, bool loop = true);
    // Боевые решения и перемещение.
    void update_phase();
    void update_movement(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks);
    void move_towards(const glm::vec3& target, float speed, float dt, const Chunk_Manager& chunks);
    bool continue_terrain_step(float dt, const Chunk_Manager& chunks);
    void begin_jump(const glm::vec3& target, int phase, bool attack_landing);
    void update_jump(float dt,const Chunk_Manager& chunks);
    void start_attack(Knight_Attack attack, const Knight_Player_View& player);
    Knight_Attack choose_attack(const Knight_Player_View& player);
    // Обработчики отдельных участков конечного автомата атаки и общего поведения.
    void update_windup(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks);
    void update_attack(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks, Knight_Tick_Result& result);
    void launch_ground_wave(const Chunk_Manager& chunks,Knight_Attack attack);
    void update_recovery(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks);
    void update_ai(float dt, const Knight_Player_View& player, const Chunk_Manager& chunks, Knight_Tick_Result& result);
};

#endif // OPTICRAFT_KNIGHT_AI_H
