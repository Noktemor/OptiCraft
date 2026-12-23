// Bosses share spawn, targeting, hitboxes and HUD reporting. Knight keeps its
// dedicated Knight_Ai implementation; the two princesses use this class.
#ifndef OPTICRAFT_BOSS_H
#define OPTICRAFT_BOSS_H

#include "mobs/Player_Armor_View.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include "mobs/Death_Admission.h"
#include <string>
#include <vector>
#include "mobs/Mob.h"
#include "mobs/Moon_Blade_Contact.h"
#include <optional>
#include "entities/effects/Status_Effects.h"
#include "mobs/Celestial_Boss_Rules.h"
#include "mobs/Boss_Choreography.h"
#include "mobs/Boss_State_Save.h"
#include "mobs/Boss_Wave_Effect.h"
#include "mobs/Rift_Watch.h"
#include "mobs/Celestial_Death.h"

class Chunk_Manager;

// Existing numeric IDs remain stable.
enum class Boss_Kind : uint8_t {
    Stone_Colossus = 0,
    Shadow_Stalker,
    Knight,
    Moon_Princess,
    Sun_Princess,
    Rift_Watch,
    Count
};

struct Boss_Stats {
    const char* label;
    const char* model_path;
    float max_health;
    float scale;
};
const Boss_Stats& boss_stats(Boss_Kind kind);

struct Boss_Player_View {
    glm::vec3 position{0.0f};
    glm::vec3 forward{0.0f, 0.0f, -1.0f};
    bool alive = true;
    float body_height = 1.8f;
    float visibility_factor = 1.f;
    Player_Armor_View armor{};
    float eye_height=1.62f;
    bool night=true;
    bool allow_solar_blast=true;
    bool wears_moon_amulet=false;
    bool prior_sun_defeated=false;
};
struct Boss_Tick_Result {
    int player_damage = 0;
    std::optional<glm::vec3> contact_source;
    std::optional<glm::vec3> sun_fire_impact;
    std::optional<Celestial_Death::Solar_Blast> solar_death_blast;
};

class Boss {
public:
    Boss(Boss_Kind kind, std::string name, const glm::vec3& spawn_position);
    bool load_model();
    Boss_Tick_Result update(float dt, const Boss_Player_View& player,
                            Chunk_Manager* chunks = nullptr, Mob_Nav::System* navigation = nullptr);
    void render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient) const;

    Boss_Kind kind() const { return m_kind; }
    Boss_State_Save::Boss_Record persistent_state() const;
    bool restore_state(const Boss_State_Save::Boss_Record&);
    const std::string& name() const { return m_name; }
    const glm::vec3& get_position() const { return m_position; }
    float get_health() const { return m_health; }
    void heal_potion(int hp) noexcept {if(hp>0&&!is_dying())m_health=std::min(float(get_max_health()),m_health+float(hp));}
    float get_max_health() const { return boss_stats(m_kind).max_health; }
    int active_parts() const;
    int max_active_parts() const {return m_kind==Boss_Kind::Moon_Princess && m_moon_daytime?8:4;}
    Boss_Choreography::Sun_Move sun_technique() const { return m_sun_move; }
    const char* sun_technique_name() const;
    bool second_phase() const { return m_kind == Boss_Kind::Sun_Princess &&
        (Celestial_Boss_Rules::sun_second_phase(m_part_health)||m_sun_relic_enrage||m_sun_night); }
    bool sun_night() const {return m_sun_night;}
    bool sun_relic_enrage() const {return m_sun_relic_enrage;}
    std::optional<bool> moon_prior_sun() const {return m_moon_prior_sun;}
    struct Reward_Plan {std::array<Item_Stack,2> items{};unsigned count=0;int xp=0;};
    std::optional<Reward_Plan>& pending_reward() {return m_pending_reward;}
    const std::optional<Reward_Plan>& pending_reward() const {return m_pending_reward;}
    float part_health(int index) const;

    void compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const;
    Mob_Hit_Result raycast_body_part(const glm::vec3& eye, const glm::vec3& direction, float reach) const;
    // satellite index 0..3, -1 = core. Moon core invulnerable while any shield survives.
    bool take_damage(float amount, const glm::vec3& attacker_position, int satellite = -1, Death_Admission admission = {});
    bool kill();
    Status_Effects& effects(){return m_effects;}
    const Status_Effects& effects() const{return m_effects;}
    bool is_dying() const { return m_dying; }
    std::optional<Rift_Watch::Tell> rift_watch_tell() const noexcept;
    const std::optional<Player_Armor_View>& visible_armor() const {return m_visible_armor;}
    bool is_removable() const;
    bool death_loot_ready() const;
    void confirm_solar_blast();
    std::optional<Celestial_Death::Solar_Light> solar_death_light() const;

    const Mob& beacon_visual() const noexcept {return m_mob;}

private:
    struct Wind_Blade {
        glm::vec3 position{0.0f};
        glm::vec3 direction{0.0f, 0.0f, -1.0f};
        float lifetime = 0.0f;
        float speed = 11.0f;
        int damage = 7;
        Mob visual;
        Moon_Blade_Contact::Geometry contact_mesh;
    };

    Boss_Kind m_kind;
    std::string m_name;
    Mob m_mob;
    std::shared_ptr<Mob_Model> m_sun_normal_model,m_sun_fire_model;
    bool m_sun_night=false;
    bool m_sun_relic_enrage=false;
    float m_sun_ascent=0.f;
    float sun_power() const;
    bool update_sun_mode(float dt,const Boss_Player_View& player,Chunk_Manager* chunks);
    glm::vec3 m_position;
    float m_health;
    Status_Effects m_effects;
    std::optional<Player_Armor_View> m_visible_armor;
    std::optional<bool> m_moon_prior_sun;
    std::optional<Reward_Plan> m_pending_reward;
    bool m_dying = false;
    float m_death_timer = 0.0f;
    float m_death_finish_time = -1.f;
    Celestial_Death::Lunar_Fall m_lunar_fall;
    Boss_Tick_Result update_death(float dt, const Boss_Player_View& player,
                                 Chunk_Manager* chunks, Mob_Nav::System* navigation);
    Boss_Tick_Result update_solar_death(float dt, const Boss_Player_View& player,
                                       Chunk_Manager* chunks, Mob_Nav::System* navigation);
    void update_lunar_death(float dt, const Chunk_Manager* chunks);
    float m_hurt_timer = 0.0f;
    float m_timer = 0.0f;
    unsigned m_phase_ticks = 0;
    int m_phase = 0;

    std::array<float, 4> m_part_health{};
    std::array<float, 8> m_part_flash{};
    std::array<Mob, 8> m_satellites;
    std::array<float, 4> m_moon_reserve_shields{};
    bool m_moon_daytime = false;
    float m_orbit_time = 0.0f;
    float m_attack_timer = 0.0f;
    unsigned m_attack_ticks = 0;
    // Sun's scripted technique timeline, not a generic attack cooldown.
    Boss_Choreography::Sun_Move m_sun_move = Boss_Choreography::Sun_Move::Idle;
    Boss_Choreography::Sun_Move m_sun_previous = Boss_Choreography::Sun_Move::Idle;
    float m_sun_timeline = 0.0f;
    unsigned m_sun_ticks = 0;
    unsigned m_sun_sequence = 0;
    unsigned m_moon_attack_sequence = 0;
    unsigned m_generic_combo_sequence = 0;
    unsigned m_generic_combo = 0;
    unsigned m_generic_hit_mask = 0;
    glm::vec3 m_sun_focus{0.0f},m_rift_focus{0.0f};
    int m_sun_active_hand = -1;
    int m_sun_aim_slot = -1;
    unsigned m_sun_contact_mask = 0;
    unsigned m_sun_hand_miss_streak = 0;
    unsigned m_sun_body_miss_streak = 0;
    bool m_sun_star_landed = false;
    Boss_Wave_Effect m_sun_wave;
    bool m_sun_body_aim_locked = false;
    glm::vec3 m_sun_body_aim{0.f};
    std::vector<Wind_Blade> m_blades;
    glm::vec3 m_previous_target_feet{0.f};
    bool m_previous_target_valid = false;
    Mob_Nav::Agent m_flight_agent;
    glm::vec3 satellite_position(int index, float orbit_time) const;
    void resolve_sun_hand(float dt, const Boss_Player_View& player, Chunk_Manager* chunks,
                          Boss_Tick_Result& result);
    void resolve_sun_body(float dt, const Boss_Player_View& player, Chunk_Manager* chunks,
                          glm::vec3 old_position, float old_yaw, float old_roll, float previous_time,
                          Boss_Tick_Result& result);
    void resolve_sun_star(float dt,const Boss_Player_View& player,Chunk_Manager* chunks,
                          bool active,Boss_Tick_Result& result);
    void update_satellites(float dt);
    void update_sun_costume();
    void fly_towards(float dt, const glm::vec3& target, float speed,
                     Chunk_Manager* chunks, Mob_Nav::System* navigation);
    void face_towards(const glm::vec3& target);
    Boss_Tick_Result update_stone_colossus(float dt, const Boss_Player_View& player, Chunk_Manager* chunks);
    Boss_Tick_Result update_rift_watch(const Boss_Player_View&,Chunk_Manager*);
    Boss_Tick_Result update_shadow_stalker(float dt, const Boss_Player_View& player, Chunk_Manager* chunks);
    void cast_moon_blades(glm::vec3 target, glm::vec3 target_velocity, Chunk_Manager* chunks);
    void spawn_moon_blade(glm::vec3 origin, glm::vec3 direction, float scale, float speed, int damage);
    Boss_Tick_Result update_moon(float dt, const Boss_Player_View& player,
                                 Chunk_Manager* chunks, Mob_Nav::System* navigation);
    Boss_Tick_Result update_sun(float dt, const Boss_Player_View& player,
                                Chunk_Manager* chunks, Mob_Nav::System* navigation);
};
#endif
