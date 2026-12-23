#include "mobs/Celestial_Progress.h"
#include "utils/configs/Config_Player.h"
#include "mobs/Sun_Hand_Contact.h"
#include "mobs/Sun_Body_Contact.h"
#include "entities/effects/Environment_Damage.h"
#include "mobs/Effect_Perception.h"
#include "core/game/Tick.h"
#include "mobs/Boss.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

const Boss_Stats& boss_stats(Boss_Kind kind) {
    static const Boss_Stats colossus{"Stone Colossus", "assets/mobs/zombie.glb", 200.0f, 2.5f};
    static const Boss_Stats stalker{"Shadow Stalker", "assets/mobs/skeleton.glb", 120.0f, 1.8f};
    static const Boss_Stats knight{"Knight", "assets/mobs/knight.glb", 1200.0f, 1.0f};
    static const Boss_Stats moon{"Принцесса Луны", "assets/mobs/moon_princess.glb", Celestial_Boss_Rules::MoonHealth, 1.0f};
    static const Boss_Stats sun{"Принцесса Солнца", "assets/mobs/sun_princess.glb", Celestial_Boss_Rules::SunHealth, 1.0f};
    static const Boss_Stats watch{"Rift Watch", "assets/mobs/rift_watch.glb", Rift_Watch::max_health, 1.f};
    switch (kind) {
        case Boss_Kind::Rift_Watch: return watch;
        case Boss_Kind::Shadow_Stalker: return stalker;
        case Boss_Kind::Knight: return knight;
        case Boss_Kind::Moon_Princess: return moon;
        case Boss_Kind::Sun_Princess: return sun;
        default: return colossus;
    }
}

namespace {
    oa::Vec3 blade_vector(glm::vec3 point) { return {point.x,point.y,point.z}; }
    glm::vec3 world_vector(oa::Vec3 point) { return {point.x,point.y,point.z}; }
    constexpr float kHurtFlashSeconds = 0.4f;
    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kBladeLifetime = 3.0f;
    glm::vec3 unit_or(const glm::vec3& v, const glm::vec3& fallback) {
        const float d = glm::dot(v, v);
        return d < 1e-5f ? fallback : v / std::sqrt(d);
    }
    bool solid_at(const Chunk_Manager& chunks, const glm::vec3& p) {
        const glm::ivec3 c = glm::ivec3(glm::floor(p));
        const auto block=Environment_Damage::resident_block(chunks,c.x,c.y,c.z);
        return !block || get_block_props(*block).is_solid;
    }
    // Rigid volume collision for short airborne dashes. Checking the entire
    // body prevents a fast AirStep from slipping through one-block walls.
    bool body_blocked(const Chunk_Manager& chunks, const glm::vec3& feet,
                      float half_width = .78f, float height = 3.45f) {
        const glm::ivec3 low = glm::ivec3(glm::floor(feet + glm::vec3(-half_width,.04f,-half_width)));
        const glm::ivec3 high = glm::ivec3(glm::floor(feet + glm::vec3(half_width,height,half_width)));
        for (int x=low.x; x<=high.x; ++x)
            for (int y=low.y; y<=high.y; ++y)
                for (int z=low.z; z<=high.z; ++z)
                    if (solid_at(chunks, glm::vec3(x,y,z))) return true;
        return false;
    }
    // Sweep short steps so a fast projectile doesn't tunnel through voxel walls.
    bool blocked_segment(const Chunk_Manager& chunks, const glm::vec3& a, const glm::vec3& b) {
        const float len = glm::distance(a, b);
        const int steps = std::max(1, static_cast<int>(std::ceil(len / 0.25f)));
        for (int i = 1; i <= steps; ++i)
            if (solid_at(chunks, glm::mix(a,b,static_cast<float>(i)/steps))) return true;
        return false;
    }
}

const char* Boss::sun_technique_name() const {
    using Boss_Choreography::Sun_Move;
    switch (m_sun_move) {
        case Sun_Move::Palm_Lance: return "Palm Lance";
        case Sun_Move::Twin_Seal: return "Twin Seal";
        case Sun_Move::Halo_Sweep: return "Halo Sweep";
        case Sun_Move::Sun_Dash: return "Sun Dash";
        case Sun_Move::Air_Step: return "Air Step";
        case Sun_Move::Rising_Kick: return "Rising Kick";
        case Sun_Move::Crown_Dance: return "Crown Dance";
        case Sun_Move::Falling_Star: return "Falling Star";
        case Sun_Move::Delayed_Palm: return "Delayed Palm";
        default: return "Idle";
    }
}

Boss::Boss(Boss_Kind kind, std::string name, const glm::vec3& spawn_position)
    : m_kind(kind), m_name(std::move(name)), m_position(spawn_position),
      m_health(boss_stats(kind).max_health) {
    m_mob.set_position(spawn_position);
    m_mob.set_scale(boss_stats(kind).scale);
    if (kind == Boss_Kind::Moon_Princess) {
        m_part_health.fill(Celestial_Boss_Rules::MoonShieldHealth);
        m_moon_reserve_shields.fill(Celestial_Boss_Rules::MoonShieldHealth);
    }
    if (kind == Boss_Kind::Sun_Princess) m_part_health.fill(Celestial_Boss_Rules::SunHandHealth);
    if (kind == Boss_Kind::Moon_Princess || kind == Boss_Kind::Sun_Princess)
        m_mob.set_movement_mode(Mob::Movement_Mode::Flying);
}

bool Boss::load_model() {
    const char* model_path = boss_stats(m_kind).model_path;
    const bool lunar = m_kind == Boss_Kind::Moon_Princess;
    const bool solar = m_kind == Boss_Kind::Sun_Princess;
    const char* scene = lunar ? "Princess" : solar ? "Normal" : nullptr;
    if (!(scene ? m_mob.load(model_path, scene) : m_mob.load(model_path))) return false;
    if(m_kind==Boss_Kind::Rift_Watch&&(!m_mob.has_animation("Idle")||
       !m_mob.has_animation("Telegraph")||!m_mob.has_animation("Attack")))return false;
    if (lunar || solar) m_mob.enable_boss_motion(
        lunar ? Boss_Motion_Profile::Moon : Boss_Motion_Profile::Sun);
    if (lunar && m_mob.has_animation("Moon_Idle"))
        m_mob.play_animation("Moon_Idle");
    else if (m_kind == Boss_Kind::Sun_Princess && m_mob.has_animation("Sun_Idle"))
        m_mob.play_animation("Sun_Idle");
    else if (m_mob.has_animation("Idle")) m_mob.play_animation("Idle");
    if (m_kind == Boss_Kind::Sun_Princess) {
        // Load the fire costume before combat; swapping an already loaded
        // compatible rig leaves the active technique and its animation time intact.
        Mob fire;
        if (!fire.load(model_path, "Fire") || !fire.has_animation("Sun_Idle"))
            return false;
        m_sun_normal_model=m_mob.model_asset();
        m_sun_fire_model = fire.model_asset();
        if (!m_sun_wave.load(true)) return false;
        update_sun_costume();
    }
    if (lunar || m_kind == Boss_Kind::Sun_Princess) {
        const int model_count = lunar ? 8 : 4;
        for (int i = 0; i < model_count; ++i) {
            if (!m_satellites[i].load(model_path, lunar ? "Shield" : "Hand")) return false;
        }
        update_satellites(0.0f);
    }
    return true;
}

void Boss::update_sun_costume() {
    const auto& costume=second_phase()?m_sun_fire_model:m_sun_normal_model;
    if (costume && m_mob.model_asset()!=costume) m_mob.use_model_asset(costume);
}

void Boss::face_towards(const glm::vec3& target) {
    glm::vec3 d = target - m_position;
    d.y = 0.0f;
    if (glm::length(d) < 0.001f) return;
    m_mob.set_yaw_degrees(glm::degrees(std::atan2(d.x, d.z)));
}

int Boss::active_parts() const {
    const int primary_count = Celestial_Boss_Rules::alive_count(m_part_health);
    return m_kind == Boss_Kind::Moon_Princess && m_moon_daytime
        ? primary_count + Celestial_Boss_Rules::alive_count(m_moon_reserve_shields)
        : primary_count;
}

float Boss::part_health(int index) const {
    if (index < 0 || index >= max_active_parts()) return 0.f;
    const float health = index < 4 ? m_part_health[index] : m_moon_reserve_shields[index - 4];
    if (m_kind != Boss_Kind::Moon_Princess || !m_moon_daytime) return health;
    return health * (Celestial_Boss_Rules::MoonDayShieldHealth / Celestial_Boss_Rules::MoonShieldHealth);
}

glm::vec3 Boss::satellite_position(int index, float orbit_time) const {
    const bool lunar = m_kind == Boss_Kind::Moon_Princess;
    const float angle = orbit_time * (lunar ? 0.9f : 1.35f) + (index % 4) * (kPi * 0.5f)
        + (index >= 4 ? kPi * 0.25f : 0.f);
    // Дневные щиты идут со сдвигом в полшага по расширенной орбите.
    const float radius = lunar ? (index >= 4 ? 2.2f : 1.65f) : 1.85f;
    const glm::vec3 orbit = m_position + glm::vec3(std::cos(angle)*radius,
        (index >= 4 ? 1.66f : 1.8f) + std::sin(orbit_time*2.0f + index)*0.28f, std::sin(angle)*radius);
    // During a palm strike, the *existing hand geometry* approaches its target,
    // then returns to orbit. The hitbox follows the same position as the mesh.
    if (m_kind == Boss_Kind::Sun_Princess && m_sun_active_hand == index &&
        Boss_Choreography::uses_hands(m_sun_move) && m_sun_aim_slot>=0) {
        const auto spec = Boss_Choreography::sun_spec(m_sun_move);
        const float pulse=Boss_Choreography::strike_pulse(m_sun_timeline,spec.tell+spec.strikes[m_sun_aim_slot]);
        return glm::mix(orbit, m_sun_focus + glm::vec3(0.0f,1.12f,0.0f), pulse * .87f);
    }
    return orbit;
}

void Boss::update_satellites(float dt) {
    m_orbit_time += dt;
    for (int i = 0; i < max_active_parts(); ++i) {
        if (part_health(i) <= 0.f) continue;
        m_part_flash[i] = std::max(0.0f, m_part_flash[i] - dt);
        m_satellites[i].set_hurt_flash(std::min(1.0f, m_part_flash[i] / kHurtFlashSeconds));
        m_satellites[i].set_position(satellite_position(i,m_orbit_time));
        m_satellites[i].set_yaw_degrees(-glm::degrees(m_orbit_time) * 0.7f);
        m_satellites[i].update(dt);
    }
}

void Boss::fly_towards(float dt, const glm::vec3& target, float speed,
                       Chunk_Manager* chunks, Mob_Nav::System* navigation) {
    speed*=m_effects.speed_factor();
    // The navigator owns 3D path planning and checks the 3-block-tall body.
    // If no path system is passed (standalone AI tests), use a simple steering fallback.
    if (chunks && navigation) {
        m_mob.navigate_flying(dt, target, speed, 1.6f, m_kind == Boss_Kind::Sun_Princess ? 4.0f : 3.5f, m_flight_agent, *navigation, *chunks);
    } else {
        const glm::vec3 step = unit_or(target - m_position, glm::vec3(0.0f)) * speed * std::min(dt, 0.05f);
        m_mob.set_position(m_position + step);
    }
    m_position = m_mob.get_position();
}

Boss_Tick_Result Boss::update(float dt, const Boss_Player_View& player,
                              Chunk_Manager* chunks, Mob_Nav::System* navigation) {
    Boss_Tick_Result result;
    dt = std::clamp(dt, 0.0f, 0.05f);
    m_hurt_timer = std::max(0.0f, m_hurt_timer - dt);
    m_mob.set_hurt_flash(m_hurt_timer / kHurtFlashSeconds);
    if (m_dying) return update_death(dt,player,chunks,navigation);
    if (m_kind == Boss_Kind::Moon_Princess && m_moon_daytime == player.night) {
        // Рассвет или закат меняет паузу, но уже видимое предупреждение не обрывается.
        m_attack_ticks = Celestial_Boss_Rules::moon_retime_attack(m_attack_ticks, m_moon_daytime, !player.night);
        m_moon_daytime = !player.night;
    }
    const int regen=m_effects.update(dt);m_health=std::min(get_max_health(),m_health+float(regen));
    const int poison=m_effects.take_poison_ticks();if(poison>0&&m_health>1.f&&(m_kind!=Boss_Kind::Moon_Princess||active_parts() == 0))m_health=std::max(1.f,m_health-float(poison));
    const bool concealed_outside=Effect_Perception::concealed(player.visibility_factor)&&
        glm::distance(player.position,m_position)>Effect_Perception::range(42.f,player.visibility_factor);
    const glm::vec3 delta=player.position-m_position;
    const float heading=glm::radians(m_mob.get_yaw_degrees());
    const glm::vec3 toward=unit_or({delta.x,0.f,delta.z},{std::sin(heading),0.f,std::cos(heading)});
    if (player.alive && glm::length(delta)<=Effect_Perception::range(42.f,player.visibility_factor) &&
        glm::dot(toward,glm::vec3(std::sin(heading),0.f,std::cos(heading)))>=-.17f &&
        (!chunks||!blocked_segment(*chunks,m_position+glm::vec3(0,boss_stats(m_kind).scale*1.6f,0),
                                   player.position+glm::vec3(0,player.eye_height,0))))
        m_visible_armor=player.armor;
    else m_visible_armor.reset();
    if (m_kind==Boss_Kind::Moon_Princess&&m_visible_armor&&!m_moon_prior_sun)
        m_moon_prior_sun=player.prior_sun_defeated;
    const bool rising=m_kind==Boss_Kind::Sun_Princess && update_sun_mode(dt,player,chunks);
    if(m_kind==Boss_Kind::Rift_Watch) {
        result=update_rift_watch(player,chunks);
    } else if(m_kind==Boss_Kind::Moon_Princess) {
        result=update_moon(dt,player,chunks,navigation);
    } else if (player.alive&&!concealed_outside) {
        switch (m_kind) {
            case Boss_Kind::Stone_Colossus: result = update_stone_colossus(dt, player, chunks); break;
            case Boss_Kind::Shadow_Stalker: result = update_shadow_stalker(dt, player, chunks); break;

            case Boss_Kind::Sun_Princess: if (!rising) result=update_sun(dt,player,chunks,navigation); break;
            default: break;
        }
    }
    else if(concealed_outside) {
        m_phase=0;m_phase_ticks=0;m_timer=0.f;m_generic_hit_mask=0;
        m_sun_move=Boss_Choreography::Sun_Move::Idle;m_sun_ticks=0;m_sun_timeline=0.f;m_sun_active_hand=-1;
        m_mob.set_roll_degrees(0.f);
        const char* idle=m_kind==Boss_Kind::Sun_Princess?"Sun_Idle":"Idle";
        if(m_mob.has_animation(idle))m_mob.play_animation(idle,true);
    }
    if (m_kind==Boss_Kind::Sun_Princess) {
        if (!player.alive||concealed_outside) m_sun_wave.cancel();
        if (result.player_damage>0) {
            result.player_damage=static_cast<int>(std::lround(result.player_damage*sun_power()));
            if (m_sun_night) result.sun_fire_impact=player.position;
        }
    }
    m_mob.set_position(m_position);
    // У контактного приёма позу задаёт тот же тик, которым проверяем удар.
    if (m_kind==Boss_Kind::Sun_Princess && Sun_Body_Contact::uses_body(m_sun_move))
        m_mob.seek_animation(m_sun_timeline);
    else
        m_mob.update(dt);
    if (m_kind == Boss_Kind::Moon_Princess || m_kind == Boss_Kind::Sun_Princess) {
        update_satellites(dt);
        m_previous_target_feet=player.position;
        m_previous_target_valid=player.alive;
    }
    return result;
}

std::optional<Rift_Watch::Tell> Boss::rift_watch_tell() const noexcept {
    if(m_kind!=Boss_Kind::Rift_Watch||m_dying||(m_phase!=1&&m_phase!=2))return {};
    const bool active=m_phase==2;
    return Rift_Watch::Tell{m_rift_focus,active?m_timer/Rift_Watch::impact:m_timer/Rift_Watch::windup,
        m_generic_combo==0?Rift_Watch::local_radius:Rift_Watch::aimed_radius,active};
}

Boss_Tick_Result Boss::update_rift_watch(const Boss_Player_View& p,Chunk_Manager* chunks) {
    namespace R=Rift_Watch;
    Boss_Tick_Result result;
    const auto transition=[&](int phase){m_phase=phase;m_phase_ticks=0;m_timer=0.f;};
    const auto eye=m_position+glm::vec3(0.f,1.65f,0.f);
    const auto see=[&](glm::vec3 at){return chunks&&!blocked_segment(*chunks,eye,at);};
    const auto valid_ground=[&](glm::vec3 ft){
        const glm::ivec3 g(glm::floor(ft-glm::vec3(0.f,.08f,0.f)));
        const auto b=chunks?Environment_Damage::resident_block(*chunks,g.x,g.y,g.z):std::nullopt;
        return b&&R::ground(*b);
    };
    const auto d=p.position-m_position;
    if(!p.alive||!chunks||glm::dot(d,d)>R::threat_range*R::threat_range||!valid_ground(m_position)){
        if(m_phase!=0||m_phase_ticks!=0){transition(0);m_mob.play_animation("Idle",true);}
        return result;
    }
    const auto elapsed=[&](float seconds){return m_phase_ticks>=Tick::cooldown_ticks(seconds);};
    m_timer=float(++m_phase_ticks)*Tick::STEP;
    switch(m_phase){
        case 0:
            face_towards(p.position);
            if(!elapsed(.70f))break;
            m_phase_ticks=Tick::cooldown_ticks(.70f);
            if(!see(p.position+glm::vec3(0.f,p.eye_height,0.f)))break;
            m_generic_combo=glm::dot(d,d)<=R::local_radius*R::local_radius&&
                (m_generic_combo_sequence%2u==0u)?0u:1u;
            m_rift_focus=m_generic_combo==0u?m_position:p.position;
            if(!valid_ground(m_rift_focus))break;
            m_generic_combo_sequence^=1u;transition(1);m_mob.play_animation("Telegraph",false);
            break;
        case 1:
            if(!elapsed(R::windup))break;
            if(const auto tell=rift_watch_tell();tell&&valid_ground(tell->center)&&
               R::in_zone(p.position,tell->center,tell->radius)&&see(p.position+glm::vec3(0.f,p.eye_height,0.f))){
                result.player_damage=m_health<=R::max_health*.5f?7:5;
                result.contact_source=m_position;
            }
            transition(2);m_mob.play_animation("Attack",false);
            break;
        case 2:if(elapsed(R::impact))transition(3);break;
        case 3:
            if(elapsed(m_health<=R::max_health*.5f?.70f:1.12f)){transition(0);m_mob.play_animation("Idle",true);}
            break;
        default:transition(0);m_mob.play_animation("Idle",true);break;
    }
    return result;
}

Boss_Tick_Result Boss::update_stone_colossus(float dt, const Boss_Player_View& player,
                                               Chunk_Manager* chunks) {
    Boss_Tick_Result result;
    const glm::vec3 aim = player.position + glm::vec3(0,1.1f,0);
    const glm::vec3 source = m_position + glm::vec3(0,2.5f,0);
    const float distance = glm::length(glm::vec2(player.position.x-m_position.x,
                                                 player.position.z-m_position.z));
    m_timer = static_cast<float>(++m_phase_ticks * Tick::STEP);
    face_towards(player.position);
    const auto impact = [&](float range, int damage, unsigned bit, float instant) {
        if (result.player_damage > 0 || (m_generic_hit_mask & bit) || m_phase_ticks < Tick::cooldown_ticks(instant)) return;
        m_generic_hit_mask |= bit;
        if (distance <= range && (!chunks || !blocked_segment(*chunks,source,aim)))
            result.player_damage += damage;
    };
    switch (m_phase) {
        case 0: // reposition and select a different authored heavy combination
            m_mob.set_roll_degrees(0.0f);
            if (distance > 4.3f) {
                const glm::vec3 towards = unit_or(glm::vec3(player.position.x-m_position.x,0,
                                                            player.position.z-m_position.z),glm::vec3(0));
                const glm::vec3 candidate = m_position + towards * (1.8f*dt*m_effects.speed_factor());
                if (!chunks || !body_blocked(*chunks,candidate,1.52f,5.0f)) m_position = candidate;
                if (m_mob.has_animation("Walk")) m_mob.play_animation("Walk",true);
            } else {
                m_generic_combo = m_generic_combo_sequence++ % 3u;
                m_generic_hit_mask = 0;
                m_phase = 1; m_timer = 0.0f; m_phase_ticks = 0;
                if (m_mob.has_animation("Idle")) m_mob.play_animation("Idle",true);
            }
            break;
        case 1: { // distinct telegraphed windups
            const float windup = m_generic_combo==0 ? 1.05f : (m_generic_combo==1 ? .83f : 1.35f);
            m_mob.set_roll_pivot_height(2.0f);
            m_mob.set_roll_degrees((m_generic_combo==1 ? -1.0f : 1.0f) *
                                   14.0f * std::min(1.0f,m_timer/windup));
            if (m_phase_ticks >= Tick::cooldown_ticks(windup)) { m_phase=2; m_timer = 0.0f; m_phase_ticks = 0; }
            break;
        }
        case 2: // slam / double sweep / wide tremor
            if (m_generic_combo==0) impact(4.6f,12,1u,.24f);
            else if (m_generic_combo==1) {
                impact(5.1f,7,1u,.17f);
                impact(5.1f,7,2u,.53f);
            } else impact(7.0f,9,1u,.35f);
            m_mob.set_roll_degrees(m_generic_combo==1 ?
                                   10.0f*std::sin(m_timer*8.0f) : -15.0f);
            if (m_phase_ticks >= Tick::cooldown_ticks(m_generic_combo==1 ? .70f : .57f)) {
                m_phase=3; m_timer = 0.0f; m_phase_ticks = 0;
            }
            break;
        case 3: // punishable recovery
            m_mob.set_roll_degrees(0.0f);
            if (m_phase_ticks >= 19) { m_phase=0; m_timer = 0.0f; m_phase_ticks = 0; }
            break;
        default: m_phase=0; m_timer = 0.0f; m_phase_ticks = 0; break;
    }
    return result;
}

Boss_Tick_Result Boss::update_shadow_stalker(float dt, const Boss_Player_View& player,
                                             Chunk_Manager* chunks) {
    Boss_Tick_Result result;
    m_timer = static_cast<float>(++m_phase_ticks * Tick::STEP);
    const glm::vec3 towards = unit_or(glm::vec3(player.position.x-m_position.x,0,
                                                player.position.z-m_position.z),glm::vec3(0,0,1));
    const float distance = glm::length(glm::vec2(player.position.x-m_position.x,
                                                 player.position.z-m_position.z));
    const glm::vec3 eye = m_position+glm::vec3(0,1.6f,0);
    const glm::vec3 target = player.position+glm::vec3(0,1.0f,0);
    face_towards(player.position);
    switch (m_phase) {
        case 0: // disappearance -> appear on one of three sides, not in blocks
            m_mob.set_roll_degrees(0.0f);
            if (m_phase_ticks >= 86) {
                const glm::vec3 behind = unit_or(glm::vec3(player.forward.x,0,player.forward.z),glm::vec3(0,0,-1));
                const glm::vec3 flank(-behind.z,0,behind.x);
                const float side = (m_generic_combo_sequence%2==0) ? 1.0f : -1.0f;
                const glm::vec3 candidate = player.position - behind*2.4f + flank*(side*.6f);
                if (!chunks || !body_blocked(*chunks,candidate,1.10f,3.6f)) m_position=candidate;
                m_generic_combo = m_generic_combo_sequence++ % 3;
                m_generic_hit_mask=0;
                m_phase=1; m_timer = 0.0f; m_phase_ticks = 0;
            }
            break;
        case 1: // short, readable tell before the ambush
            m_mob.set_roll_pivot_height(1.4f);
            m_mob.set_roll_degrees(12.0f * std::min(1.0f,m_timer/.64f));
            if (m_phase_ticks >= 13) { m_phase=2; m_timer = 0.0f; m_phase_ticks = 0; }
            break;
        case 2: { // hook -> second slice, or long sliding cut
            const bool can_hit = distance<=(m_generic_combo==2 ? 3.25f : 2.65f) &&
                (!chunks || !blocked_segment(*chunks,eye,target));
            if (m_generic_combo==2 && m_timer<.35f) {
                const glm::vec3 candidate=m_position+towards*(4.0f*dt*m_effects.speed_factor());
                if (!chunks || !body_blocked(*chunks,candidate,1.10f,3.6f)) m_position=candidate;
            }
            const float first = m_generic_combo==0 ? .22f : (m_generic_combo==1 ? .17f : .32f);
            if (!(m_generic_hit_mask&1u) && m_phase_ticks >= Tick::cooldown_ticks(first)) {
                m_generic_hit_mask|=1u;
                if (can_hit) result.player_damage+=6;
            }
            if (result.player_damage == 0 && m_generic_combo==1 && !(m_generic_hit_mask&2u) && m_phase_ticks >= 10) {
                m_generic_hit_mask|=2u;
                if (can_hit) result.player_damage+=5;
            }
            m_mob.set_roll_degrees(14.0f*std::sin(m_timer*7.0f));
            if (m_phase_ticks >= 13) { m_phase=3;m_timer = 0.0f; m_phase_ticks = 0; }
            break;
        }
        case 3:
            m_mob.set_roll_degrees(0.0f);
            if (m_phase_ticks >= 13) { m_phase=0; m_timer = 0.0f; m_phase_ticks = 0; }
            break;
        default: m_phase=0;m_timer = 0.0f; m_phase_ticks = 0;break;
    }
    return result;
}

void Boss::spawn_moon_blade(glm::vec3 origin, glm::vec3 direction, float scale, float speed, int damage) {
    if (m_blades.size() >= 12) return;
    Wind_Blade blade;
    if (!blade.visual.load(boss_stats(m_kind).model_path, "Wind_Blade")) return;
    blade.position = origin;
    blade.direction = direction;
    blade.speed = speed;
    blade.damage = damage;
    blade.visual.set_scale(scale);
    blade.visual.set_position(origin);
    const float yaw = std::atan2(direction.x, direction.z);
    blade.visual.set_yaw_degrees(glm::degrees(yaw));
    const auto mesh = blade.visual.model_asset();
    blade.contact_mesh = Moon_Blade_Contact::build(std::span(mesh->get_cpu_vertices()),
        std::span(mesh->get_cpu_indices()), scale, yaw,
        [](const Mob_Vertex& vertex) { return blade_vector(vertex.position); });
    if (!blade.contact_mesh.triangles.empty()) m_blades.push_back(std::move(blade));
}

void Boss::cast_moon_blades(glm::vec3 target, glm::vec3 target_velocity, Chunk_Manager* chunks) {
    const unsigned pattern = m_moon_attack_sequence++ % (m_moon_daytime ? 5u : 3u);
    const glm::vec3 origin = m_position + glm::vec3(0.f, 1.8f, 0.f);
    const glm::vec3 forward = unit_or(target - origin, glm::vec3(0.f, 0.f, -1.f));
    const glm::vec3 right = unit_or(glm::vec3(forward.z, 0.f, -forward.x), glm::vec3(1.f, 0.f, 0.f));
    if (pattern == 3) {
        // Клещи: два клинка сходятся с разных сторон, а не расходятся от центра.
        for (float side : {-1.f, 1.f}) {
            const glm::vec3 flank = origin + right * (1.3f * side);
            if (!chunks || !blocked_segment(*chunks, origin, flank))
                spawn_moon_blade(flank, unit_or(target - flank, forward), .78f, 13.f, 8);
        }
        return;
    }
    if (pattern == 4) {
        // Лунное копьё: узкий быстрый снаряд летит в упреждённую точку, но не наводится после броска.
        constexpr float spear_speed = 21.f;
        const float lead_time = std::min(glm::distance(target, origin) / spear_speed, .22f);
        const glm::vec3 tracking_target = target + target_velocity * lead_time + glm::vec3(0.f, -.45f, 0.f);
        spawn_moon_blade(origin, unit_or(tracking_target - origin, forward), .58f, spear_speed, 10);
        return;
    }
    const int blade_count = static_cast<int>(pattern) + 1;
    for (int i = 0; i < blade_count; ++i) {
        const float spread = (static_cast<float>(i) - .5f * (blade_count - 1)) * .26f;
        spawn_moon_blade(origin, unit_or(forward + right * spread, forward), .85f, 11.f, 7);
    }
}

Boss_Tick_Result Boss::update_moon(float dt, const Boss_Player_View& player,
                                  Chunk_Manager* chunks, Mob_Nav::System* navigation) {
    Boss_Tick_Result result;
    const glm::vec3 player_eye = player.position + glm::vec3(0.0f, 1.5f, 0.0f);
    const glm::vec3 away = unit_or(glm::vec3(m_position.x - player.position.x,0,m_position.z - player.position.z),glm::vec3(1,0,0));
    // Заход на малой высоте оставляет щиты и тело доступными даже без лука.
    const bool swooping = Celestial_Boss_Rules::moon_swooping(m_orbit_time * (m_moon_daytime ? 1.2f : 1.f));
    const unsigned cooldown_ticks = Celestial_Boss_Rules::moon_cooldown_ticks(m_moon_daytime);
    const unsigned windup_start = cooldown_ticks - Celestial_Boss_Rules::MoonWindupTicks;
    const bool winding_up = m_attack_ticks >= windup_start;
    const char* anim = winding_up ? "Moon_Cast" : swooping ? "Moon_Swoop" : "Moon_Idle";
    if (m_mob.has_animation(anim)) m_mob.play_animation(anim, true);
    // 19 тиков предупреждения одинаковы ночью и днём; меняется только пауза между атаками.
    m_mob.set_animation_speed(winding_up ? 2.7f / .95f : 1.f);
    const float radius = swooping ? 2.55f : (m_moon_daytime ? 5.6f : 6.4f);
    const float altitude = swooping ? 0.45f : 2.5f + 0.4f*std::sin(m_orbit_time);
    const glm::vec3 target = player.position + away * radius + glm::vec3(0,altitude,0);
    if (player.alive && glm::distance(player.position,m_position) < Effect_Perception::range(42.f,player.visibility_factor)) {
        fly_towards(dt, target, m_moon_daytime ? 3.8f : 3.1f, chunks, navigation);
        face_towards(player.position);
        m_attack_timer = static_cast<float>(++m_attack_ticks * Tick::STEP);
        m_mob.set_roll_pivot_height(1.65f);
        const float warning_time = winding_up ? float(m_attack_ticks - windup_start) * Tick::STEP : 0.f;
        m_mob.set_roll_degrees(10.f * std::sin(warning_time * 2.4f));
        if (m_attack_ticks >= cooldown_ticks) {
            m_attack_timer = 0.f;
            m_attack_ticks = 0;
            const glm::vec3 moved = player.position - m_previous_target_feet;
            const glm::vec3 target_velocity = m_previous_target_valid && glm::length(moved) < 1.5f && dt > .001f
                ? moved / dt : glm::vec3(0.f);
            cast_moon_blades(player_eye, target_velocity, chunks);
        }
    }
    else {
        m_attack_timer=0.f;m_attack_ticks=0;m_mob.set_roll_degrees(0.f);m_mob.set_animation_speed(1.f);
        if(m_mob.has_animation("Moon_Idle"))m_mob.play_animation("Moon_Idle",true);
    }
    const glm::vec3 feet=m_previous_target_valid && glm::distance(m_previous_target_feet,player.position)<1.5f
        ? m_previous_target_feet : player.position;
    const float half=Config::player_width*.5f;
    const oa::Translating_Box player_box{blade_vector(feet+glm::vec3(-half,0,-half)),
        blade_vector(feet+glm::vec3(half,player.body_height,half)),blade_vector(player.position-feet)};
    float first_player_contact=Moon_Blade_Contact::no_contact;
    for (auto& blade : m_blades) {
        const glm::vec3 delta=blade.direction*(blade.speed*dt);
        const glm::vec3 next=blade.position+delta;
        blade.lifetime+=dt;
        const auto sweep=[&](const oa::Translating_Box& box) {
            return Moon_Blade_Contact::first_contact(blade.contact_mesh,blade_vector(blade.position),
                                                   blade_vector(delta),box);
        };
        float wall_time=Moon_Blade_Contact::no_contact;
        if (chunks) {
            const glm::ivec3 low=glm::ivec3(glm::floor(glm::min(blade.position,next)+world_vector(blade.contact_mesh.min)));
            const glm::ivec3 high=glm::ivec3(glm::floor(glm::max(blade.position,next)+world_vector(blade.contact_mesh.max)));
            for (int x=low.x; x<=high.x; ++x)
                for (int y=low.y; y<=high.y; ++y)
                    for (int z=low.z; z<=high.z; ++z) {
                        const auto block=Environment_Damage::resident_block(*chunks,x,y,z);
                        if (block && !get_block_props(*block).is_solid) continue;
                        const oa::Vec3 corner{float(x),float(y),float(z)};
                        wall_time=std::min(wall_time,sweep({corner,corner+oa::Vec3{1,1,1},{}}));
                    }
        }
        const float hit=player.alive?sweep(player_box):Moon_Blade_Contact::no_contact;
        if (hit < wall_time) {
            if (hit < first_player_contact) {
                first_player_contact=hit;
                result.player_damage=blade.damage;
                // Щит проверяет направление прилета, а не положение Луны в этот тик.
                result.contact_source=blade.position+delta*hit-blade.direction;
            }
            blade.lifetime=kBladeLifetime;
        } else if (std::isfinite(wall_time)) {
            blade.lifetime=kBladeLifetime;
        } else {
            blade.position=next;
            blade.visual.set_position(next);
        }
    }
    m_blades.erase(std::remove_if(m_blades.begin(),m_blades.end(),[](const Wind_Blade& blade) {
        return blade.lifetime >= kBladeLifetime;
    }),m_blades.end());
    return result;
}

float Boss::sun_power() const {
    return m_sun_night?Celestial_Progress::sun_night_power:
        (m_sun_relic_enrage?Celestial_Progress::sun_relic_power:1.f);
}

bool Boss::update_sun_mode(float dt,const Boss_Player_View& player,Chunk_Manager* chunks) {
    if (m_visible_armor && ((*m_visible_armor)[1]==Celestial_Progress::mantle||player.wears_moon_amulet))
        m_sun_relic_enrage=true;
    if (m_sun_night!=player.night) {
        m_sun_night=player.night;
        m_sun_ascent=m_sun_night?.52f:0.f;
        if (m_sun_night) {
            // Ночная фаза прерывает старое окно удара и начинает подъём.
            m_sun_move=Boss_Choreography::Sun_Move::Idle;
            m_sun_ticks=0;
            m_sun_timeline=0.f;
            m_sun_active_hand=m_sun_aim_slot=-1;
            m_sun_contact_mask=0;
            m_sun_wave.cancel();
            m_flight_agent.reset();
            if (m_mob.has_animation("Sun_Idle")) m_mob.play_animation("Sun_Idle",true);
        }
    }
    update_sun_costume();
    if (m_sun_ascent<=0.f || !player.alive) return false;
    m_sun_ascent=std::max(0.f,m_sun_ascent-dt);
    for (int sub=0;sub<3;++sub)
        m_mob.move_flying(dt/3.f,{0,22.f,0},[&](const glm::vec3& feet){
            return chunks&&body_blocked(*chunks,feet,.78f,4.f);
        });
    m_position=m_mob.get_position();
    face_towards(player.position);
    return true;
}

Boss_Tick_Result Boss::update_sun(float dt, const Boss_Player_View& player,
                                 Chunk_Manager* chunks, Mob_Nav::System* navigation) {
    using namespace Boss_Choreography;
    Boss_Tick_Result result;
    const float initial_distance = glm::distance(player.position, m_position);
    if (initial_distance > 42.0f) {
        if (m_mob.has_animation("Sun_Idle")) m_mob.play_animation("Sun_Idle",true);
        m_sun_move = Sun_Move::Idle;
        m_sun_wave.cancel();
        m_sun_timeline = 0.0f; m_sun_ticks = 0;
        m_sun_active_hand = -1;
        m_mob.set_roll_degrees(0.0f);
        return result;
    }
    const int hands = active_parts();
    const auto move_animation = [](Sun_Move move) -> const char* {
        switch (move) {
            case Sun_Move::Palm_Lance: return "Sun_Palm_Lance";
            case Sun_Move::Twin_Seal: return "Sun_Twin_Seal";
            case Sun_Move::Halo_Sweep: return "Sun_Halo_Sweep";
            case Sun_Move::Sun_Dash: return "Sun_Sun_Dash";
            case Sun_Move::Air_Step: return "Sun_Air_Step";
            case Sun_Move::Rising_Kick: return "Sun_Rising_Kick";
            case Sun_Move::Crown_Dance: return "Sun_Crown_Dance";
            case Sun_Move::Falling_Star: return "Sun_Falling_Star";
            case Sun_Move::Delayed_Palm: return "Sun_Delayed_Palm";
            default: return "Sun_Idle";
        }
    };
    if (m_sun_move == Sun_Move::Idle) {
        m_sun_move = choose_sun_move(hands, initial_distance, m_sun_previous, m_sun_sequence++);
        if (m_sun_relic_enrage && hands>=3 && initial_distance<=11.f)
            m_sun_move=m_sun_previous==Sun_Move::Halo_Sweep?Sun_Move::Twin_Seal:Sun_Move::Halo_Sweep;
        // После повторных промахов меняем темп и не спамим одним типом захвата.
        if (uses_hands(m_sun_move) && m_sun_hand_miss_streak>=2 && m_sun_previous!=Sun_Move::Air_Step) {
            m_sun_move=Sun_Move::Air_Step;
            m_sun_hand_miss_streak=0;
        }
        if (Sun_Body_Contact::uses_body(m_sun_move) && m_sun_body_miss_streak>=2 &&
            initial_distance<8.f) {
            // Не повторяем промахнувшийся вид атаки: меняем траекторию подхода.
            m_sun_move=m_sun_previous==Sun_Move::Sun_Dash?Sun_Move::Air_Step:Sun_Move::Sun_Dash;
            m_sun_body_miss_streak=0;
        }
        m_sun_timeline = 0.0f; m_sun_ticks = 0;
        m_sun_active_hand = -1;
        m_sun_body_aim_locked=false;
        m_sun_star_landed=false;
        m_sun_aim_slot=-1;
        m_sun_contact_mask=0;
        const char* anim = move_animation(m_sun_move);
        if (m_mob.has_animation(anim)) m_mob.play_animation(anim, false);
    }
    // A broken hand is never required to damage the core. All four may be
    // alive when the princess dies; the fiery costume is not a health gate.
    if (uses_hands(m_sun_move) && hands == 0) {
        m_sun_move = Sun_Move::Air_Step;
        m_sun_body_aim_locked=false;
        m_sun_contact_mask=0;
        m_sun_timeline = 0.0f; m_sun_ticks = 0;
        if (m_mob.has_animation("Sun_Air_Step")) m_mob.play_animation("Sun_Air_Step", false);
    }
    const glm::vec3 old_position=m_position;
    const float old_yaw=m_mob.get_yaw_degrees();
    const float old_roll=m_mob.roll_degrees();
    const float previous_time=m_sun_timeline;
    const bool uses_body=Sun_Body_Contact::uses_body(m_sun_move);
    const bool is_star=m_sun_move==Sun_Move::Falling_Star;
    const Move_Spec spec = sun_spec(m_sun_move);
    m_sun_timeline = static_cast<float>(++m_sun_ticks * Tick::STEP);
    const float t = m_sun_timeline;
    const bool active = t >= spec.tell && t <= spec.tell + spec.active;
    const bool recovering = t > spec.tell + spec.active;
    if ((uses_body||is_star) && active && !m_sun_body_aim_locked) {
        // Последняя позиция перед атакой, а не самонаведение на игрока.
        m_sun_body_aim=player.position;
        m_sun_body_aim_locked=true;
    }
    const glm::vec3 aim=((uses_body||is_star) && active)?m_sun_body_aim:player.position;

    // The air is a virtual floor: standing, circling, side-stepping and
    // launching into attacks do not require a voxel under the feet.
    // Сохраняем базис шага до конца удара, иначе при пересечении цели
    // тангенс внезапно меняется на противоположный.
    const float yaw=glm::radians(old_yaw);
    const bool locked_basis=uses_body && active && previous_time>=spec.tell;
    const glm::vec3 away=locked_basis?glm::vec3(-std::sin(yaw),0,-std::cos(yaw)):
        unit_or(glm::vec3(m_position.x-aim.x,0,m_position.z-aim.z),glm::vec3(1,0,0));
    const glm::vec3 tangent(-away.z,0,away.x);
    const float side = (m_sun_sequence & 1u) ? 1.0f : -1.0f;
    float orbit_radius = hands == 0 ? 2.25f : 3.65f;
    float altitude = hands == 0 ? .45f : 1.15f;
    float lateral = side * (hands == 0 ? 1.2f : 1.8f);
    float speed = Celestial_Boss_Rules::sun_speed(m_part_health);
    if (m_sun_move == Sun_Move::Sun_Dash) {
        orbit_radius = active ? .18f : (recovering ? 3.0f : 3.65f);
        altitude = active ? .035f : .3f;
        speed += active ? 12.0f : 2.0f;
        lateral = active ? 0.f : lateral*.3f;
    } else if (m_sun_move == Sun_Move::Air_Step) {
        orbit_radius=active?.85f:2.5f;
        altitude=active?.23f:.55f;
        lateral=active?.18f:side*1.35f;
        speed += active ? 7.f : 1.f;
    } else if (m_sun_move == Sun_Move::Rising_Kick) {
        orbit_radius=active?.88f:2.2f;
        altitude=active?.08f+.45f*std::clamp((t-spec.tell)/spec.active,0.f,1.f):.2f;
        lateral=active?-.19f:side*.30f;
        speed += active ? 6.0f : 0.0f;
    } else if (m_sun_move == Sun_Move::Falling_Star) {
        orbit_radius=active?.48f:1.55f;
        altitude=active?.03f:3.1f;
        lateral=active?0.f:lateral*.45f;
        speed+=active?15.f:1.f;
    } else if (m_sun_move == Sun_Move::Crown_Dance) {
        orbit_radius=active?.8f:1.75f;
        altitude=active?.035f:.12f;
        lateral=active?.66f*std::cos((t-spec.tell-.20f)*8.267f):.65f;
        speed += active?6.f:0.f;
    } else if (m_sun_move == Sun_Move::Halo_Sweep) {
        lateral *= active ? 2.7f : 1.2f;
        orbit_radius = active ? 2.0f : orbit_radius;
        speed += active ? 4.0f : 0.0f;
    } else if (m_sun_move == Sun_Move::Delayed_Palm) {
        orbit_radius=active?.55f:1.8f;
        altitude=active?.025f:.14f;
        lateral=active?.35f:.58f;
        speed += active ? 7.f : 0.f;
    }
    if (recovering) speed *= .55f;
    speed*=sun_power();
    const float hover = .08f * std::sin(m_orbit_time*3.0f);
    const glm::vec3 target = aim + away*orbit_radius + tangent*lateral +
                             glm::vec3(0,altitude+((uses_body||is_star)?0.f:hover),0);
    // Author-directed close-quarters steps are immediate, rather than waiting
    // for a new async A* request each time the choreographed target changes.
    // The navigation system resumes for approach, anticipation and recovery.
    const bool quick_step = active && (uses_body || m_sun_move==Sun_Move::Falling_Star);
    if (quick_step) {
        m_flight_agent.reset();
        const glm::vec3 delta=target-m_position;
        const float approach_speed=(uses_body||is_star)?std::min(speed,glm::length(delta)*10.f):speed;
        const glm::vec3 desired_velocity=unit_or(delta,glm::vec3(0))*approach_speed*m_effects.speed_factor();
        for (int substep=0; substep<3; ++substep) {
            m_mob.move_flying(dt/3.0f,desired_velocity,[&](const glm::vec3& feet) {
                return chunks && body_blocked(*chunks,feet,.78f,4.0f);
            });
        }
        m_position = m_mob.get_position();
    } else {
        fly_towards(dt,target,speed,chunks,navigation);
    }
    if (!uses_body || !active || previous_time<spec.tell) face_towards(aim);
    else m_mob.set_yaw_degrees(old_yaw);
    const int previous_active_hand=m_sun_active_hand;
    m_sun_active_hand = -1;
    if (uses_hands(m_sun_move) && hands > 0) {
        float strongest_pulse = 0.0f;
        int strike_slot = -1;
        for (int i=0;i<3;++i) if (spec.strikes[i] >= 0.0f) {
            const float pulse = strike_pulse(t,spec.tell + spec.strikes[i]);
            if (pulse > strongest_pulse) { strongest_pulse=pulse; strike_slot=i; }
        }
        if (strike_slot >= 0) {
            // Каждая рука наносит один читаемый взмах в зафиксированную точку.
            // Следующий взмах может выбрать другую цель; предыдущий не доводится за игроком.
            if (strike_slot!=m_sun_aim_slot) {
                m_sun_aim_slot=strike_slot;
                m_sun_focus=player.position;
                int ordinal=0;
                for (int hand=0;hand<4;++hand) if (m_part_health[hand]>0.f) {
                    if (ordinal++==(strike_slot%hands)) {m_sun_active_hand=hand;break;}
                }
            } else if (previous_active_hand>=0 && m_part_health[previous_active_hand]>0.f) {
                // Уничтоженная рука отменяет свой взмах. Другая не может
                // внезапно появиться в середине уже начатой траектории.
                m_sun_active_hand=previous_active_hand;
            }
        }
    }

    // Крен всего тела дополняет позу костей; те же углы читает расчёт попадания.
    m_mob.set_roll_pivot_height(1.6f);
    float tilt = active ? 14.0f : (recovering ? -6.0f : 5.0f);
    if (m_sun_move == Sun_Move::Crown_Dance || m_sun_move == Sun_Move::Halo_Sweep)
        tilt += active ? 12.0f*std::sin((t-spec.tell)*9.0f) : 0.0f;
    if (m_sun_move == Sun_Move::Falling_Star) tilt = active ? 22.0f : -12.0f;
    m_mob.set_roll_degrees(side * tilt);

    if (uses_hands(m_sun_move)) resolve_sun_hand(dt,player,chunks,result);
    else if (uses_body)
        resolve_sun_body(dt,player,chunks,old_position,old_yaw,old_roll,previous_time,result);
    else if (is_star)
        resolve_sun_star(dt,player,chunks,active,result);
    if (m_sun_ticks >= Tick::cooldown_ticks(spec.tell + spec.active + spec.recovery)) {
        if (uses_hands(m_sun_move))
            m_sun_hand_miss_streak=m_sun_contact_mask?0u:std::min(m_sun_hand_miss_streak+1,2u);
        if (uses_body||is_star)
            m_sun_body_miss_streak=m_sun_contact_mask?0u:std::min(m_sun_body_miss_streak+1,2u);
        m_sun_previous = m_sun_move;
        m_sun_move = Sun_Move::Idle;
        m_sun_timeline = 0.0f; m_sun_ticks = 0;
        m_sun_active_hand = -1;
        if (m_mob.has_animation("Sun_Idle")) m_mob.play_animation("Sun_Idle", true);
    }
    return result;
}

void Boss::resolve_sun_star(float dt,const Boss_Player_View& player,Chunk_Manager* chunks,
                            bool active,Boss_Tick_Result& result) {
    const auto spec=Boss_Choreography::sun_spec(Boss_Choreography::Sun_Move::Falling_Star);
    if (active && !m_sun_star_landed && m_sun_timeline>=spec.tell+.27f) {
        // Само касание земли запускает эффект; таймер разрешает посадку,
        // но не выдаёт урон по кругу, если босс пролетел в воздухе.
        const auto floor=chunks?Boss_Wave_Effect::ground_under(*chunks,m_position,.44f):
            std::optional<float>{m_sun_body_aim.y};
        if (floor && std::abs(m_position.y-*floor)<=.44f) {
            m_sun_star_landed=true;
            const glm::vec3 origin{m_position.x,*floor+.04f,m_position.z};
            m_sun_wave.start(origin,spec.range,12.f*sun_power(),20u,glm::radians(m_mob.get_yaw_degrees()),spec.damage);
            if (m_sun_night) result.sun_fire_impact=origin;
        }
    }
    const glm::vec3 previous=m_previous_target_valid?m_previous_target_feet:player.position;
    if (const int damage=m_sun_wave.update(dt,chunks,previous,player.position,
                                           player.body_height,player.alive);damage>0) {
        m_sun_contact_mask|=1u;
        result.player_damage=damage;
        result.contact_source=m_sun_wave.origin();
    }
}

void Boss::resolve_sun_body(float dt,const Boss_Player_View& player,Chunk_Manager* chunks,
                            glm::vec3 old_position,float old_yaw,float old_roll,float previous_time,
                            Boss_Tick_Result& result) {
    using namespace Sun_Body_Contact;
    if (!player.alive || !(dt>0.f)) return;
    const auto spec=Boss_Choreography::sun_spec(m_sun_move);
    const glm::vec3 feet=m_previous_target_valid && glm::distance(m_previous_target_feet,player.position)<1.5f
        ? m_previous_target_feet : player.position;
    const float half=Config::player_width*.5f;
    const oa::Translating_Box target{blade_vector(feet+glm::vec3(-half,0,-half)),
        blade_vector(feet+glm::vec3(half,player.body_height,half)),blade_vector(player.position-feet)};
    const float yaw_delta=std::remainder(m_mob.get_yaw_degrees()-old_yaw,360.f);

    for (int strike=0;strike<3;++strike) {
        const unsigned bit=1u<<strike;
        if ((m_sun_contact_mask&bit)!=0) continue;
        const auto span=window(m_sun_move,spec,strike,previous_time,m_sun_timeline,dt);
        if (!(span.update_end>span.update_begin)) continue;

        auto points=probes(m_sun_move,strike);
        Paths paths{};
        // Три точки времени на тик: та же кость, клип, позиция и наклон,
        // которые получает рендер. Только в активном окне строим траектории.
        for (std::size_t i=0;i<points.size();++i) {
            if (!points[i].joint) continue;
            const int bone=m_mob.bone_index(points[i].joint);
            const std::array<glm::vec3,1> local{world_vector(points[i].local)};
            for (std::size_t j=0;j<paths[i].size();++j) {
                const float a=static_cast<float>(j)*.5f;
                std::array<glm::vec3,1> world{};
                if (!m_mob.sample_joint_points(bone,std::lerp(previous_time,m_sun_timeline,a),
                        glm::mix(old_position,m_position,a),old_yaw+yaw_delta*a,local,world,
                        std::lerp(old_roll,m_mob.roll_degrees(),a))) {
                    points[i].joint=nullptr;
                    break;
                }
                paths[i][j]={a*dt,blade_vector(world[0])};
            }
        }
        const auto hit=first_contact(points,paths,span,dt,m_mob.get_scale(),target,
            [&](const oa::Sweep_Contact& contact,oa::Vec3 previous_probe) {
                if (!chunks) return true;
                const float a=static_cast<float>(contact.update_time)/dt;
                const glm::vec3 point=world_vector(contact.point);
                const glm::vec3 source=glm::mix(old_position,m_position,a)+glm::vec3(0,.9f,0);
                const glm::vec3 victim=glm::mix(feet,player.position,a)+glm::vec3(0,player.body_height*.5f,0);
                return !blocked_segment(*chunks,world_vector(previous_probe),point) &&
                       !blocked_segment(*chunks,source,point) && !blocked_segment(*chunks,point,victim);
            });
        if (hit.status!=oa::Sweep_Status::Hit) continue;
        m_sun_contact_mask|=bit;
        // Не смешиваем результат касания, нужный ИИ, с поглощением урона щитом.
        if (result.player_damage==0) {
            result.player_damage=spec.damage;
            result.contact_source=old_position;
        }
    }
}

void Boss::resolve_sun_hand(float dt,const Boss_Player_View& player,Chunk_Manager* chunks,
                            Boss_Tick_Result& result) {
    using namespace Boss_Choreography;
    if (!player.alive || m_sun_active_hand<0 || m_sun_aim_slot<0 || !(dt>0.f)) return;
    const unsigned bit=1u<<m_sun_aim_slot;
    if ((m_sun_contact_mask&bit)!=0 || m_part_health[m_sun_active_hand]<=0.f) return;
    const Move_Spec spec=sun_spec(m_sun_move);
    const float strike=spec.tell+spec.strikes[m_sun_aim_slot];
    const float last_frame=m_sun_timeline-dt;
    const float first=std::max(spec.tell,strike-.18f)-last_frame;
    const float last=std::min(spec.tell+spec.active,strike+.13f)-last_frame;
    if (last<=0.f || first>=dt) return;

    const auto& hand=m_satellites[m_sun_active_hand];
    const glm::vec3 from=hand.get_position();
    const glm::vec3 to=satellite_position(m_sun_active_hand,m_orbit_time+dt);
    const float yaw_from=glm::radians(hand.get_yaw_degrees());
    const float yaw_to=-(m_orbit_time+dt)*.7f;
    const glm::vec3 feet=m_previous_target_valid && glm::distance(m_previous_target_feet,player.position)<1.5f
        ? m_previous_target_feet : player.position;
    const float half=Config::player_width*.5f;
    const oa::Translating_Box target{blade_vector(feet+glm::vec3(-half,0,-half)),
        blade_vector(feet+glm::vec3(half,player.body_height,half)),blade_vector(player.position-feet)};
    const auto hit=Sun_Hand_Contact::first_contact(blade_vector(from),blade_vector(to),yaw_from,yaw_to,
        hand.get_scale(),dt,first,last,target,[&](const oa::Sweep_Contact& contact){
            if (!chunks) return true;
            const float a=std::clamp(static_cast<float>(contact.update_time)/dt,0.f,1.f);
            const glm::vec3 point=world_vector(contact.point);
            const glm::vec3 hand_position=glm::mix(from,to,a);
            const glm::vec3 body=glm::mix(feet,player.position,a)+glm::vec3(0,player.body_height*.5f,0);
            return !blocked_segment(*chunks,from,hand_position) && !blocked_segment(*chunks,hand_position,point)
                && !blocked_segment(*chunks,point,body);
        });
    if (hit.status!=oa::Sweep_Status::Hit) return;
    m_sun_contact_mask|=bit;
    result.player_damage=spec.damage;
    result.contact_source=from;
}

Mob_Hit_Result Boss::raycast_body_part(const glm::vec3& eye, const glm::vec3& direction, float reach) const {
    Mob_Hit_Result hit = m_mob.raycast_body_part(eye,direction,reach);
    for (int i = 0; i < max_active_parts(); ++i) {
        if (part_health(i) <= 0.f) continue;
        const glm::vec3 p = m_satellites[i].get_position();
        const glm::vec3 radius = m_kind == Boss_Kind::Moon_Princess ? glm::vec3(.44f,.52f,.30f) : glm::vec3(.59f,.74f,.36f);
        const float dist = mob_ray_aabb(eye,direction,p-radius,p+radius,reach);
        if (dist >= 0.0f && (!hit || dist < hit.distance)) {
            hit.distance = dist;
            hit.zone = Mob_Hit_Zone::Torso;
            hit.subpart = i;
        }
    }
    return hit;
}

bool Boss::take_damage(float amount, const glm::vec3& attacker_position, int satellite, Death_Admission admission) {
    (void)attacker_position;
    if (m_dying || amount <= 0.0f) return false;
    if ((m_kind == Boss_Kind::Moon_Princess || m_kind == Boss_Kind::Sun_Princess) && satellite >= 0) {
        if (satellite >= max_active_parts()) return false;
        const bool lunar = m_kind == Boss_Kind::Moon_Princess;
        auto& shield_or_hand = satellite < 4 ? m_part_health : m_moon_reserve_shields;
        const float damage = lunar ? Celestial_Boss_Rules::moon_shield_damage(amount, m_moon_daytime) : amount;
        if (Celestial_Boss_Rules::damage_satellite(shield_or_hand, satellite % 4, damage)) {
            m_part_flash[satellite] = kHurtFlashSeconds;
            if (!lunar) update_sun_costume();
        }
        return false;
    }
    if (m_kind == Boss_Kind::Moon_Princess && active_parts() > 0) return false;
    const float next_health = std::max(0.0f, m_health - amount*m_effects.damage_factor());
    if (next_health <= 0.f && !admission()) return false;
    m_health = next_health;
    m_hurt_timer = kHurtFlashSeconds;
    return m_health <= 0.0f && kill();
}

bool Boss::kill() {
    if (m_dying) return false;
    m_health = 0.0f;
    m_dying = true;
    m_mob.disable_boss_motion();
    m_visible_armor.reset();
    m_death_timer = 0.0f;
    m_blades.clear();
    m_sun_wave.cancel();
    m_sun_move = Boss_Choreography::Sun_Move::Idle;
    m_sun_active_hand = -1;
    m_death_finish_time = -1.f;
    m_lunar_fall = {};
    if (m_kind == Boss_Kind::Sun_Princess || m_kind == Boss_Kind::Moon_Princess) {
        m_mob.set_roll_degrees(0.f);
        m_mob.set_animation_speed(1.f);
        if (m_kind == Boss_Kind::Sun_Princess) {
            if (m_sun_fire_model) m_mob.use_model_asset(m_sun_fire_model);
            m_mob.play_animation("Sun_Idle");
        } else {
            m_mob.set_roll_pivot_height(Celestial_Death::moon_pivot_y);
            m_mob.play_animation("Moon_Idle");
        }
    } else {
        m_mob.set_roll_pivot_height(boss_stats(m_kind).scale * 0.5f);
        m_mob.set_roll_degrees(90.f);
    }
    return true;
}

void Boss::compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const {
    const float s = boss_stats(m_kind).scale;
    const float half = m_kind==Boss_Kind::Rift_Watch ? Rift_Watch::half_width : 0.6f*s;
    const float height = m_kind == Boss_Kind::Sun_Princess ? 4.0f :
                         m_kind == Boss_Kind::Moon_Princess ? 3.25f :
                         m_kind == Boss_Kind::Rift_Watch ? Rift_Watch::height : 2.0f*s;
    out_min = glm::vec3(m_position.x-half,m_position.y,m_position.z-half);
    out_max = glm::vec3(m_position.x+half,m_position.y+height,m_position.z+half);
}

void Boss::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient) const {
    const bool visible=!m_effects.has(Status_Effect::Invisibility);
    if(visible && !(m_kind == Boss_Kind::Sun_Princess && m_dying && m_death_finish_time >= 0.f))
        m_mob.render(shader,view,projection,ambient);
    if (m_dying) return;
    m_sun_wave.render(shader,view,projection);
    if (visible&&(m_kind == Boss_Kind::Moon_Princess || m_kind == Boss_Kind::Sun_Princess)) {
        for (int i = 0; i < max_active_parts(); ++i) if (part_health(i) > 0.f)
            m_satellites[i].render(shader,view,projection,ambient);
    }
    for (const auto& blade : m_blades) blade.visual.render(shader,view,projection,ambient);
}

Boss_State_Save::Boss_Record Boss::persistent_state() const {
    Boss_State_Save::Boss_Record r;
    r.kind=static_cast<unsigned>(m_kind);r.name=m_name;r.position=m_position;
    r.health=m_health;r.phase=m_phase;r.phase_ticks=m_phase_ticks;r.timer=m_timer;
    r.attack_timer=m_attack_timer;r.attack_ticks=m_attack_ticks;r.orbit=m_orbit_time;
    r.combo=m_generic_combo;r.combo_sequence=m_generic_combo_sequence;r.hit_mask=m_generic_hit_mask;
    r.moon_sequence=m_moon_attack_sequence;r.sun_move=static_cast<unsigned>(m_sun_move);
    r.fight_flags=unsigned(m_sun_relic_enrage)|(unsigned(m_sun_night)<<1)|
        (m_moon_prior_sun?4u:0u)|(m_moon_prior_sun.value_or(false)?8u:0u);
    r.sun_previous=static_cast<unsigned>(m_sun_previous);r.sun_ticks=m_sun_ticks;
    r.sun_sequence=m_sun_sequence;r.sun_timeline=m_sun_timeline;
    r.active_hand=m_sun_active_hand;r.focus=m_sun_focus;r.parts=m_part_health;
    if (m_kind == Boss_Kind::Moon_Princess)
        r.moon_shields = Boss_State_Save::Moon_Shield_Record{m_moon_reserve_shields, m_moon_daytime};
    if (m_dying && (m_kind==Boss_Kind::Moon_Princess || m_kind==Boss_Kind::Sun_Princess)) {
        Boss_State_Save::Death_Record death;
        death.elapsed=m_death_timer;
        death.finished_at=m_death_finish_time;
        death.yaw=std::remainder(m_mob.get_yaw_degrees(),360.f);
        death.lunar=m_lunar_fall;
        if (m_pending_reward) {
            death.count=m_pending_reward->count;
            death.xp=m_pending_reward->xp;
            for (unsigned n=0;n<death.items.size() && n<death.count;++n)
                death.items[n]=static_cast<unsigned>(m_pending_reward->items[n].type);
        }
        r.death=death;
    }
    r.effects=m_effects.serialize();return r;
}

bool Boss::restore_state(const Boss_State_Save::Boss_Record& r) {
    if(!Boss_State_Save::valid(r)||r.kind!=static_cast<unsigned>(m_kind)||
       r.health>boss_stats(m_kind).max_health)return false;
    for(float h:r.parts)if(h>(m_kind==Boss_Kind::Moon_Princess?Celestial_Boss_Rules::MoonShieldHealth:
                            m_kind==Boss_Kind::Sun_Princess?Celestial_Boss_Rules::SunHandHealth:0.f))return false;
    // Сначала восстанавливаем фазы и здоровье. Визуальные клипы и агенты пути создаются отдельно.
    m_position=r.position;m_mob.set_position(m_position);m_health=r.health;m_phase=r.phase;
    m_phase_ticks=r.phase_ticks;m_timer=r.timer;m_attack_timer=r.attack_timer;
    m_attack_ticks=r.attack_ticks;m_orbit_time=r.orbit;m_generic_combo=r.combo;
    m_generic_combo_sequence=r.combo_sequence;m_generic_hit_mask=r.hit_mask;
    if(m_kind==Boss_Kind::Rift_Watch){
        // No resuming a warned hit when the reconstructed scene never showed its mark.
        m_phase=0;m_phase_ticks=0;m_timer=0.f;m_rift_focus={};
        m_generic_combo_sequence=r.combo_sequence%2u;
    }
    m_moon_attack_sequence=r.moon_sequence;
    m_sun_relic_enrage=(r.fight_flags&1u)!=0;
    m_sun_night=(r.fight_flags&2u)!=0;
    m_moon_prior_sun=(r.fight_flags&4u)?std::optional<bool>{(r.fight_flags&8u)!=0}:std::nullopt;
    m_sun_move=static_cast<Boss_Choreography::Sun_Move>(r.sun_move);
    m_sun_previous=static_cast<Boss_Choreography::Sun_Move>(r.sun_previous);
    m_sun_ticks=r.sun_ticks;m_sun_sequence=r.sun_sequence;
    m_sun_timeline=r.sun_timeline;m_sun_active_hand=r.active_hand;m_sun_focus=r.focus;
    m_sun_aim_slot=-1;m_sun_contact_mask=0;m_sun_hand_miss_streak=0;
    m_sun_body_aim_locked=false;m_sun_body_miss_streak=0;
    m_sun_star_landed=false;m_sun_wave.cancel();
    if (Boss_Choreography::uses_hands(m_sun_move) || Sun_Body_Contact::uses_body(m_sun_move) ||
        m_sun_move==Boss_Choreography::Sun_Move::Falling_Star) {
        // После загрузки нет прежней траектории и маски касаний.
        // Не возобновляем частично отыгранный контактный удар.
        m_sun_move=Boss_Choreography::Sun_Move::Idle;
        m_sun_active_hand=-1;m_sun_ticks=0;m_sun_timeline=0.f;
    }
    m_part_health=r.parts;
    if (m_kind == Boss_Kind::Moon_Princess) {
        m_moon_daytime = r.moon_shields && r.moon_shields->daytime;
        // Старое сохранение без щитов не должно повторно закрывать уже открытое тело.
        m_moon_reserve_shields.fill(Celestial_Boss_Rules::alive_count(r.parts) > 0
            && r.health == Celestial_Boss_Rules::MoonHealth ? Celestial_Boss_Rules::MoonShieldHealth : 0.f);
        if (r.moon_shields) m_moon_reserve_shields = r.moon_shields->reserves;
    }
    m_previous_target_valid=false;
    update_sun_costume();
    if(!r.effects.empty()&&!m_effects.deserialize(r.effects))return false;
    if (r.death) {
        // kill() только настраивает позу и отключает бой. Не пересчитываем
        // победу, список предметов или XP при восстановлении.
        if (!kill()) return false;
        const auto& death=*r.death;
        m_death_timer=death.elapsed;
        m_death_finish_time=death.finished_at;
        m_lunar_fall=death.lunar;
        m_mob.set_yaw_degrees(death.yaw);
        if (m_kind==Boss_Kind::Moon_Princess) {
            auto visual=m_position;
            if (m_death_finish_time>=0.f) visual.y=m_lunar_fall.settled_visual_y;
            m_mob.set_position(visual);
            m_mob.set_pitch_degrees(-m_lunar_fall.backward_angle);
        }
        if (death.count) {
            Reward_Plan plan;
            plan.count=death.count;
            plan.xp=death.xp;
            for (unsigned n=0;n<plan.count;++n) plan.items[n]={static_cast<Block_Types>(death.items[n]),1};
            m_pending_reward=plan;
        }
        return true;
    }
    update_satellites(0.f);
    return true;
}

#include "mobs/Boss_Death_Sequence.inc"
