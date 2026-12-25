#include "core/game/Difficulty_Rules.h"
#include "physics/Surface_Drag.h"
#include "physics/Soul_Sand_Surface.h"
#include "world/blocks/Glass_Panes.h"
#include <string_view>
#include "entities/effects/Updraft.h"
#include "utils/profiling/Orgasm_Contact_Trace.h"
#include "utils/profiling/Orgasm_Route.h"
#include "entities/player/Thorn_Crown.h"
//
// Created by noktemor on 11.02.2026.
//

#include "utils/configs/Config_Physics.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Player_Limits.h"
#include "entities/player/Player.h"
#include "entities/player/Golden_Food.h"
#include "entities/player/Rotten_Flesh.h"
#include "entities/player/Food_Risk.h"
#include "entities/player/Poisonous_Potato.h"
#include "world/fishing/Puffer_Fish.h"
#include <random>
#include "physics/Liquid_Physics.h"
#include "physics/Ice_Motion.h"
#include "world/blocks/Packed_Ice.h"
#include "world/enchanting/Tide_Tread.h"
#include "physics/Slime_Landing.h"
#include "physics/Bed_Landing.h"
#include "physics/Bed_Collision.h"
#include "world/blocks/Bed_Mechanics.h"
#include "world/crafting/Hay_Bale.h"
#include "physics/Amber_Slide.h"
#include "physics/Web_Contact.h"
#include "entities/effects/Environment_Damage.h"
#include "entities/effects/Player_Blast_Motion.h"
#include "utils/logging/Logger.h"
#include <cstdlib>
#include "world/blocks/Block_Types.h"
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Snow_Layers.h"
#include <cmath>
#include "entities/player/Airfoil_Flight.h"
#include "entities/player/Player_Swept_Residency.h"
#include "entities/player/Player_Axis_Collision.h"
#include "entities/player/Climb_Rules.h"
#include <algorithm>
#ifdef OPTICRAFT_ORGASM_HARDWARE_PROBE
#include <chrono>
#include <filesystem>
#endif

bool Player::boost_airfoil(){
    if(!m_airfoil_open||m_airfoil_boost>0)return false;
    m_airfoil_boost=Airfoil_Flight::boost_seconds;
    return true;
}

void Player::update_airfoil(float dt,const Chunk_Manager& chunks){
    m_airfoil_seconds+=dt;
    m_velocity=Airfoil_Flight::advance(m_velocity,m_view_forward,dt,m_airfoil_boost>0.f);
    m_airfoil_boost=std::max(0.f,m_airfoil_boost-dt);
    m_fall_start_height=m_position.y;
    m_on_ground=false;
    m_impulse=glm::vec3(0);
    m_blast_motion={};
    const unsigned n=Airfoil_Flight::steps(m_velocity*dt);
    const float step=dt/float(n);
    const auto resident=[&](glm::vec3 feet) {
        // Retain the former airfoil altitude rule; test the full swept body
        // for all other section boundaries, including the current section.
        if(feet.y<Config::world_min_y || feet.y+m_size.y-.01f>Config::world_max_y)return false;
        return Player_Swept_Residency::ready(chunks,m_position,feet,m_size,0.f,
            [](glm::ivec3 p){Mesh_Trace::point("org_block",p,1);});
    };
    const float horizontal=get_horizontal_speed();
    for(unsigned i=0;i<n;++i){
        auto desired=m_position+m_velocity*step;
        if(!resident(desired))return; // задерживаем перемещение, но не телепортируем и не пробиваем границу
        for(int axis:{0,2,1}){
            auto next=m_position;next[axis]+=m_velocity[axis]*step;
            if(!resident(next))return;
            if(!collides_at(next,chunks)){m_position=next;continue;}
            if(axis==1){
                const bool landing=m_velocity.y<0.f;
                m_on_ground=landing;
                m_velocity.y=0;
                if(landing){close_airfoil();return;}
            }else{
                m_velocity[axis]=0.f;
                if(m_fall_damage_enabled&&horizontal>12.f)
                    take_damage(std::min(10,int((horizontal-10.f)*.5f)));
                close_airfoil();
                return;
            }
        }
    }
}

Player::Player()
    : m_position(0.0f, 10.0f, 0.0f)
    , m_velocity(0.0f)
    , m_size(Config::player_width, Config::player_height, Config::player_width)
    , m_on_ground(false)
    , m_eye_height(Config::player_eye_height)
    , m_move_speed(Config::player_move_speed)
    , m_jump_force(Config::player_jump_force)
    , m_gravity(Config::player_gravity)
    , m_view_forward(0.0f, 0.0f, -1.0f)
    , m_view_right(1.0f, 0.0f, 0.0f)
    , m_standing_height(Config::player_height)
    , m_standing_eye_height(Config::player_eye_height)
    , m_health(Config::player_max_health)
    , m_max_health(Config::player_max_health)
{}

void Player::update(float delta_time, const Chunk_Manager& chunk_manager) {
    m_cactus_collision=false;
    m_attack_free_fall=false;
#ifdef OPTICRAFT_ORGASM_HARDWARE_PROBE
    // A fresh, isolated creative benchmark world only. The script creates
    // the start token after teleport confirmation; ordinary builds omit
    // the entire route. Real swept residency/collision remain active.
    static const char* token=std::getenv("OPTICRAFT_ORGASM_STRESS_START");
    static const int seconds=[](){
        const char* v=std::getenv("OPTICRAFT_ORGASM_STRESS_SECONDS");
        if(!v)return 60;
        char* end=nullptr;const long n=std::strtol(v,&end,10);
        return end!=v&&!*end&&n>=5&&n<=600?int(n):60;
    }();
    // Benchmark only: default keeps the architectural 300 blocks/s target;
    // 500 exercises the same maximum as ordinary boosted creative flight.
    static const float stressSpeed=[](){
        const char* v=std::getenv("OPTICRAFT_ORGASM_STRESS_SPEED");
        return v&&std::string_view(v)=="500"?Config::player_fly_max_speed:300.f;
    }();
    static auto began=std::chrono::steady_clock::time_point{};
    static bool completed=false;
    bool stressFlight=false;
    if(token&&!completed&&!m_fall_damage_enabled&&!m_noclip&&!m_is_riding){
        const auto now=std::chrono::steady_clock::now();
        if(began==std::chrono::steady_clock::time_point{}){
            std::error_code ec;
            if(std::filesystem::exists(token,ec)&&!ec&&m_position.y>=200.f){
                glm::vec3 next=m_position;next.z-=stressSpeed*delta_time;
                if(Player_Swept_Residency::ready(chunk_manager,m_position,next,m_size,0.f,
                    [](glm::ivec3){ })){
                    began=now;
                    Mesh_Trace::event("qa_flight_begin",int(stressSpeed),seconds);
                }
                else Mesh_Trace::event("qa_flight_wait_body",1);
            }
        }
        if(began!=std::chrono::steady_clock::time_point{}){
            if(now-began<std::chrono::seconds(seconds)){
                stressFlight=true;m_is_flying=true;
                m_pending_input={1.f,0.f,false,false};
            }else{
                completed=true;m_pending_input={0.f,0.f,false,false};m_velocity=glm::vec3(0.f);
                Mesh_Trace::event("qa_flight_complete",seconds,int(stressSpeed));
            }
        }
    }
    struct HardwareTravel {
        const glm::vec3& p;glm::vec3 before;float dt;bool active;const Chunk_Manager& world;
        ~HardwareTravel(){
            if(!active)return;
            const auto k=world.get_chunk_coords_for_world(int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
            const double dist=std::hypot(double(p.x-before.x),double(p.z-before.z));
            Mesh_Trace::event("qa_flight_step",int64_t(p.x*1000),int64_t(p.y*1000),int64_t(p.z*1000),
                int64_t(dist*1000000),int64_t(dt*1000000),world.is_chunk_loaded(k.x,k.y,k.z));
        }
    } hardwareTravel{m_position,m_position,delta_time,stressFlight,chunk_manager};
#endif
    const Orgasm_Trace::Contact contact{m_position,m_size,chunk_manager};
    if(Orgasm_Trace::Route::enabled()){
        // One player per dedicated benchmark process. Keep the contact sensor
        // active even when a missing section would have stopped real movement.
        m_test_route.step(delta_time,m_position,m_velocity);
        Mesh_Trace::event("oc_overlap",collides_at(m_position,chunk_manager));
        return;
    }
    const bool continuing_amber_slide=m_amber_sliding;
    const float updraft_time=m_health>0?m_effects.updraft_remaining():0.f;
    m_amber_sliding=false;
    if(m_health>0){
        add_exhaustion(m_effects.hunger_exhaustion(delta_time));
        heal(m_effects.update(delta_time,m_thorn_crown?Thorn_Crown::negative_timer_rate:1.f));
        const int poison=m_effects.take_poison_ticks();
        if(poison>0&&m_fall_damage_enabled)
            m_health=std::max(1,m_health-m_absorption.pass_damage(poison));
    }

    if (m_is_riding) {
        // Сидит в седле: позицию выставляет лошадь, собственная физика не нужна.
        m_velocity = glm::vec3(0.0f);
        m_on_ground = true;
        m_fall_start_height = m_position.y;
        m_pending_input = {0.0f, 0.0f, false, false};
        m_ground_motion={};
        return;
    }

    // Двойной прыжок (творческий режим): фронт нажатия Space в пределах окна — переключает полёт.
    // Работает до ветки полёта, чтобы переключение уже действовало в этом же кадре.
    const bool jump_down = m_pending_input.jump;
    const bool jump_pressed = jump_down && !m_jump_was_down;
    m_jump_was_down = jump_down;
    m_jump_tap_timer = std::max(0.0f, m_jump_tap_timer - delta_time);
    if (jump_pressed && m_double_jump_flight) {
        if (m_jump_tap_timer > 0.0f) {
            m_jump_tap_timer = 0.0f;
            toggle_flying();
        } else {
            m_jump_tap_timer = Config::double_jump_window_seconds;
        }
    }

    const glm::vec3 frame_start_position = m_position;
    glm::vec3 forward(m_view_forward.x, 0.0f, m_view_forward.z);
    glm::vec3 right(m_view_right.x, 0.0f, m_view_right.z);

    if (glm::length(forward) > 0.001f) {
        forward = glm::normalize(forward);
    }
    if (glm::length(right) > 0.001f) {
        right = glm::normalize(right);
    }
    // В полёте присед не меняет рост — Shift там используется для спуска.
    if (!m_is_flying) {
        update_crouch(chunk_manager);
    }

    // Вода: тело тормозит и сносится течением; в полёте воду игнорируем.
    const Liquid_Physics::Sample wet = m_is_flying
        ? Liquid_Physics::Sample{}
        : Liquid_Physics::sample(chunk_manager, m_position, m_size.y);
    const auto web_cell=[&](int x,int y,int z){return Environment_Damage::resident_block(chunk_manager,x,y,z);};
    const bool web=!m_is_flying&&Web_Contact::inside(int(std::floor(m_position.x)),int(std::floor(m_position.z)),
                                                 m_position.y,m_size.y,web_cell);
    Climb_Rules::Contact climb;
    if(!m_is_flying&&!wet.body_in_liquid&&!web){
        // The occupied character column, feet through torso. Never read an
        // unresident section as a ladder or use a wall behind the player.
        const int x=int(std::floor(m_position.x)),z=int(std::floor(m_position.z));
        const int low=int(std::floor(m_position.y+.01f)),high=int(std::floor(m_position.y+m_size.y*.5f));
        for(int y=low;y<=high&&!climb.attached;++y)if(auto b=web_cell(x,y,z)){
            if(Ladder_Mount::ladder(*b)){
                const auto facing=chunk_manager.get_block_meta_world(x,y,z);
                if(Ladder_Mount::state({x,y,z},facing,[&](glm::ivec3 q){return web_cell(q.x,q.y,q.z);},*b)==
                   Ladder_Mount::State::Supported)climb={true,true,facing};
            }else if(Climb_Rules::vine(*b))climb={true,false,0};
            else if(*b!=Block_Types::Air&&get_block_props(*b).shape==Block_Shape::Trapdoor){
                const auto facing=Climb_Rules::trapdoor_extension(*b,{x,y,z},chunk_manager.get_block_meta_world(x,y,z),
                    [&](glm::ivec3 q){return web_cell(q.x,q.y,q.z);},
                    [&](glm::ivec3 q){return chunk_manager.get_block_meta_world(q.x,q.y,q.z);});
                if(facing)climb={true,true,*facing};
            }
        }
    }
    m_in_liquid = wet.body_in_liquid;
    m_attack_free_fall=!wet.body_in_liquid&&!web&&!climb.attached&&!m_is_flying;
    tick_breath(delta_time, wet.head_in_liquid,wet.head_resident);

    const bool can_glide=m_airfoil_equipped&&m_health>0&&!m_is_flying&&!wet.body_in_liquid&&!web&&!climb.attached;
    if(!can_glide)close_airfoil();
    if(Airfoil_Flight::can_deploy(m_airfoil_equipped,jump_pressed,m_on_ground,m_velocity.y,can_glide))
        m_airfoil_open=true;
    if(m_airfoil_open){
        m_ground_motion={};
        update_airfoil(delta_time,chunk_manager);
        m_pending_input={0.f,0.f,false,false};
        return;
    }

    // Shift на земле: медленная ходьба (подкрадывание). В полёте Shift — спуск, скорость не трогаем.
    const bool sneaking = !m_is_flying && m_pending_input.crouch;
    // Бег: Ctrl на земле при движении вперёд; при приседе и в полёте не работает.
    const bool sprint_allowed = !m_hunger_enabled || m_food_level > 6;
    const bool sprinting = sprint_allowed && !m_is_flying && !sneaking && m_pending_input.sprint && m_pending_input.forward > 0.0f;
    const bool sprint_ground=sprinting&&!wet.body_in_liquid&&!web&&!climb.attached&&m_on_ground;
    const float mantle_factor=m_moon_mantle?.96f:1.f;
    const float halo_acceleration=m_sun_halo?1.5f:1.f;
    m_crown_sprint=Thorn_Crown::advance_sprint(m_crown_sprint,
        delta_time*mantle_factor*halo_acceleration,m_thorn_crown&&sprint_ground);
    // Разгон ореола действует и без венца, а зелья скорости считаются отдельно.
    m_halo_sprint=m_sun_halo&&sprint_ground
        ? std::min(1.f,m_halo_sprint+delta_time*mantle_factor*halo_acceleration) : 0.f;
    const auto footing=glm::ivec3(glm::floor(m_position-glm::vec3(0.f,.08f,0.f)));
    const auto floor=!m_is_flying&&m_on_ground?web_cell(footing.x,footing.y,footing.z):std::optional<Block_Types>{};
    const bool ice=!wet.body_in_liquid&&!web&&!climb.attached&&(floor==Block_Types::Ice||floor==Block_Types::Frost_Sheet||floor==Packed_Ice::block);
    float liquid_drag=Liquid_Physics::horizontal_drag(wet);
    if(m_tide_tread_level>0&&wet.body_in_liquid&&
       (m_pending_input.forward!=0.f||m_pending_input.strafe!=0.f)&&
       Liquid_Physics::tide_tread_water(chunk_manager,m_position,m_size.y))
        liquid_drag=Tide_Tread::horizontal_drag(liquid_drag,m_tide_tread_level,m_on_ground);
    const float flight_speed=m_pending_input.sprint?Config::player_fly_max_speed:m_fly_speed;
    const float current_speed = (m_is_flying ? flight_speed
    : (sneaking ? m_move_speed * Config::player_sneak_speed_multiplier
           : (sprinting ? m_move_speed * Config::player_sprint_speed_multiplier : m_move_speed)))
        * liquid_drag * m_effects.speed_factor()
        * (m_is_flying?1.f:mantle_factor) * (Thorn_Crown::sprint_factor(m_crown_sprint)+.20f*m_halo_sprint)
        * Surface_Drag::factor(floor,sneaking);
    if(floor==Block_Types::Slime_Block&&(m_pending_input.forward!=0.f||m_pending_input.strafe!=0.f)&&std::getenv("OPTICRAFT_SURFACE_TRACE"))
        LOG_INFO("[Surface] Slime speed="+std::to_string(current_speed)+" sneak="+std::to_string(sneaking));

    glm::vec2 desired{};
    if (m_pending_input.forward != 0.0f || m_pending_input.strafe != 0.0f) {
        glm::vec3 move_direction=forward*m_pending_input.forward+right*m_pending_input.strafe;
        if(glm::length(move_direction)>0.001f){
            move_direction=glm::normalize(move_direction);
            desired=glm::vec2(move_direction.x,move_direction.z)*current_speed;
        }
    }
    m_ground_motion=Ice_Motion::advance(m_ground_motion,desired,delta_time,ice,sneaking);
    m_velocity.x=m_ground_motion.x;m_velocity.z=m_ground_motion.y;
    // Импульс от инструмента и течение воды прибавляются поверх движения игрока.
    m_velocity.x += m_impulse.x + wet.flow.x;
    m_velocity.z += m_impulse.z + wet.flow.z;
    glm::vec2 blast{};
    const float impulse_decay=std::exp(-Config::impulse_drag * delta_time);
    if(m_blast_motion!=glm::vec2{}){
        blast=Player_Blast_Motion::movement({m_velocity.x,m_velocity.z},m_blast_motion);
        m_velocity.x+=blast.x;
        m_velocity.z+=blast.y;
        m_blast_motion*=impulse_decay*(web?.5f:1.f);
        if(glm::dot(m_blast_motion,m_blast_motion)<.0004f)m_blast_motion={};
    }
    if(web){m_velocity.x*=Web_Contact::walk_factor;m_velocity.z*=Web_Contact::walk_factor;m_impulse*=.5f;}
    m_impulse *= impulse_decay;
    if (glm::length(m_impulse) < 0.02f) m_impulse = glm::vec3(0.0f);
    // Потолок горизонтальной скорости (движение + импульсы инструментов + течение воды).
    const float horizontal_limit=m_is_flying?Config::player_fly_max_speed:Config::player_max_speed;
    if (const float horizontal = glm::length(glm::vec2(m_velocity.x, m_velocity.z));
        horizontal > horizontal_limit) {
        const float k = horizontal_limit / horizontal;
        m_velocity.x *= k;
        m_velocity.z *= k;
        m_impulse.x *= k;
        m_impulse.z *= k;
    }

#if defined(OPTICRAFT_ORGASM_HARDWARE_PROBE)
    if(stressFlight&&!m_noclip){m_velocity.x=0.f;m_velocity.z=-stressSpeed;}
#endif
#if defined(OPTICRAFT_ENABLE_ORGASM_SURVIVAL_PROBE)
    // Compiled only into the disposable QA executable. Keep normal gameplay
    // speed limits unchanged; exercise the same gravity/axis collision and
    // authoritative residency guards at the requested synthetic travel speed.
    if(m_fall_damage_enabled&&!m_is_flying&&!m_noclip&&
       std::getenv("OPTICRAFT_ORGASM_SURVIVAL_PROBE")){
        const float n=glm::length(glm::vec2(m_velocity.x,m_velocity.z));
        if(n>.01f){m_velocity.x*=300.f/n;m_velocity.z*=300.f/n;}
    }
#endif
    if (m_is_flying) {
        if (m_pending_input.jump) {
            m_velocity.y = flight_speed;
        } else if (m_pending_input.crouch) {
            m_velocity.y = -flight_speed;
        } else {
            m_velocity.y = 0.0f;
        }

        // The limit applies to combined 3D motion too, not merely the
        // horizontal component when climbing or descending at boost speed.
        if(const float speed=glm::length(m_velocity);speed>Config::player_fly_max_speed){
            const float k=Config::player_fly_max_speed/speed;
            m_velocity*=k;m_impulse*=k;
        }
        m_on_ground = false;
        if (m_noclip) {
            m_position += m_velocity * delta_time;
        } else {
            move_flying_with_collision(delta_time, chunk_manager);
        }

        m_pending_input = {0.0f, 0.0f, false, false};   // <-- не забудьте 4-й false
        return;
    }
    // Отслеживание падения (урон при приземлении — см. ниже применение apply_fall_damage()).
    // "Было ли на земле" смотрим ДО сброса m_on_ground этим кадром — иначе прыжок или шаг
    // с края всегда выглядел бы как "уже в воздухе". Пока падение продолжается,
    // m_fall_start_height держит наивысшую точку с начала падения (на случай, если игрок
    // ещё поднимается после прыжка, прежде чем начать падать).
    const bool was_on_ground = m_on_ground;
    if (was_on_ground) {
        m_fall_start_height = m_position.y;
    } else {
        m_fall_start_height = std::max(m_fall_start_height, m_position.y);
    }

    const bool lifting=updraft_time>0.f&&Updraft::eligible(m_fall_damage_enabled,m_is_riding,
        m_airfoil_open,m_is_flying,wet.body_in_liquid,web);
    // Прыжок. В воде прыжок — гребок вверх, а не отскок от земли.
    if (m_pending_input.jump && m_on_ground && !wet.body_in_liquid && !lifting && !climb.attached) {
        m_velocity.y = m_jump_force * m_effects.jump_factor();
        m_on_ground = false;
        add_exhaustion(Config::exhaustion_jump * (sprinting ? 4.f : 1.f));
    }

    if (wet.body_in_liquid) {
        if (m_pending_input.jump) {
            // Не сглаживаем гребок: на поверхности скорость иначе успевала упасть до выхода
            // центра тела из жидкого блока, и игрок снова проваливался в воду.
            m_velocity.y = std::max(m_velocity.y,
                                    std::max(Config::water_swim_up_speed, m_jump_force));
        } else {
            m_velocity.y = Liquid_Physics::swim_vertical_velocity(wet, true, false,
                m_velocity.y, delta_time, m_pending_input.crouch, true);
        }
    } else {
        if(lifting)m_velocity.y=Updraft::velocity(m_velocity.y,m_gravity*(m_moon_amulet?.55f:1.f),
                                                   delta_time,updraft_time,true);
        else m_velocity.y += m_gravity * delta_time * (m_moon_amulet?.55f:1.f);
    }
    if(web){m_velocity.y=Web_Contact::vertical(m_velocity.y);m_fall_start_height=m_position.y;}
    if(climb.attached&&!lifting){
        const glm::vec3 wish=forward*m_pending_input.forward+right*m_pending_input.strafe;
        m_velocity.y=Climb_Rules::vertical(climb,m_velocity.y,wish,m_pending_input.jump,m_pending_input.crouch);
        const float horizontal=glm::length(glm::vec2(m_velocity.x,m_velocity.z));
        if(horizontal>Climb_Rules::horizontal_limit){
            const float factor=Climb_Rules::horizontal_limit/horizontal;m_velocity.x*=factor;m_velocity.z*=factor;
        }
        m_fall_start_height=m_position.y;
    }

    m_on_ground = false;

    glm::vec3 target = m_position;

    // Подкрадывание: пока стоим на земле, шаг, после которого под ногами пусто, отменяется —
    // игрок не падает с края блока (как в Minecraft). Прыжок/падение в воздухе не ограничиваем.
    const bool edge_guard = sneaking && was_on_ground && !climb.attached && m_velocity.y <= 0.0f;
    auto leaves_ground = [&](const glm::vec3& p) {
        return edge_guard &&
               !collides_at(p - glm::vec3(0.0f, Config::player_sneak_edge_drop, 0.0f), chunk_manager);
    };

    // Authoritative sections, including any supporting block below the
    // feet. A procedural fallback may disagree with edited saved geometry.
    const auto resident_sweep=[&](glm::vec3 next,float support_depth,int reason) {
        if(reason==2&&(next.y+.001f<Config::world_min_y||next.y+m_size.y-.001f>Config::world_max_y))return false;
        return Player_Swept_Residency::ready(chunk_manager,m_position,next,m_size,support_depth,
            [reason](glm::ivec3 p){Mesh_Trace::point("org_block",p,reason);});
    };
    // Подъём на полблока (ступеньки): упёрлись на земле — пробуем шагнуть на полблока выше,
    // если над шагом свободно. Прыжок при этом не нужен.
    auto try_step_up = [&](const glm::vec3& horizontal) -> bool {
        if (!was_on_ground || sneaking) return false;
        glm::vec3 raised = horizontal;
        raised.y = m_position.y + Config::player_step_height;
        if (m_fall_damage_enabled && !resident_sweep(raised,.05f,5)) return false;
        if (collides_at(raised, chunk_manager)) return false;
        m_position = raised;
        return true;
    };

    const auto motion_collision=[&](glm::vec3 p){
        const bool hit=collides_at(p,chunk_manager);
        // The collision resolver can leave a substep gap. Capture exact
        // cactus contact at the attempted body instead of expanding the
        // stationary hazard by the entire movement step.
        if(hit&&m_fall_damage_enabled&&!m_cactus_collision)
            m_cactus_collision=Environment_Damage::cactus_body(chunk_manager,p,m_size.x*.5f,m_size.y)>0;
        return hit;
    };
    const float support_depth=m_fall_damage_enabled?(sneaking?Config::player_sneak_edge_drop:.05f):0.f;
    target.x += m_velocity.x * delta_time;
    if((m_fall_damage_enabled || blast.x!=0.f) &&
       !resident_sweep(target,support_depth,blast.x!=0.f?2:4)){
        m_velocity.x=0.f;m_ground_motion.x=0.f;
        m_impulse.x=0.f;
        m_blast_motion.x=0.f;
    } else if (Player_Axis_Collision::first_contact(m_position,target,0,m_size.x,
                   [&](glm::vec3 p){return motion_collision(p)||leaves_ground(p);})) {
        if (!try_step_up(target)) {
            target.x = m_position.x;
            m_velocity.x = 0.0f;m_ground_motion.x=0.f;
            m_impulse.x = 0.0f;
            m_blast_motion.x=0.f;
        }
    } else {
        m_position.x = target.x;
    }

    target = m_position;
    target.y += m_velocity.y * delta_time;
    // Check authoritative data before any secondary descent/landing queries.
    // Unknown data holds the last safe owner position; it cannot reset fall
    // state through a guessed web or amber surface.
    bool waiting_for_terrain=false;
    const bool ascending_updraft=lifting&&m_velocity.y>0.f;
    if (ascending_updraft && target.y+m_size.y-.001f>Config::world_max_y) {
        waiting_for_terrain=true;
    } else if (m_fall_damage_enabled || ascending_updraft) {
        waiting_for_terrain=!resident_sweep(target,m_velocity.y<0.f?.05f:0.f,3);
    }
    const auto vertical_probe=[&](glm::vec3 p){return motion_collision(p);};
    bool vertical_checked=false,vertical_hit=false;
    if(!waiting_for_terrain && Player_Axis_Collision::needs_sweep(target.y-m_position.y,m_size.y)){
        vertical_hit=Player_Axis_Collision::first_contact(m_position,target,1,m_size.y,vertical_probe);
        vertical_checked=true;
    }
    const float amber_threshold=continuing_amber_slide?Amber_Slide::slide_speed:Amber_Slide::fall_threshold;
    if(!waiting_for_terrain&&!was_on_ground&&!wet.body_in_liquid&&!web&&m_velocity.y<amber_threshold){
        const auto side=Amber_Slide::face_contact(target.x,target.z,m_size.x*.5f,m_size.y,m_position.y,target.y,
            [&](int x,int y,int z){return web_cell(x,y,z)==Block_Types::Amber_Resin;});
        if(side){
            const auto descent=Amber_Slide::descend(m_position.y,*side,m_velocity.y,delta_time);
            auto adjusted=glm::vec3(target.x,descent.y,target.z);
            if(!Player_Axis_Collision::first_contact(m_position,adjusted,1,m_size.y,vertical_probe)){
                target=adjusted;m_velocity.y=descent.velocity;
                m_fall_start_height=target.y;m_amber_sliding=true;
                vertical_checked=true;vertical_hit=false;
            }
        }
    }
    bool caught_web=false;
    // An already-colliding solid always wins over a web behind it.
    if(!waiting_for_terrain&&!web&&m_velocity.y<-Web_Contact::downward_speed&&std::floor(target.y)<std::floor(m_position.y)){
        if(const auto edge=Web_Contact::descending_into(int(std::floor(target.x)),int(std::floor(target.z)),
                                                        m_position.y,target.y,web_cell);edge){
            auto adjusted=glm::vec3(target.x,*edge,target.z);
            if(!Player_Axis_Collision::first_contact(m_position,adjusted,1,m_size.y,vertical_probe)){
                target=adjusted;
                m_velocity.y=Web_Contact::vertical(m_velocity.y);
                m_fall_start_height=*edge;
                caught_web=true;
                vertical_checked=true;vertical_hit=false;
            }
        }
    }
    if (waiting_for_terrain) {
        m_velocity.y = 0.0f;
    } else if (vertical_checked?vertical_hit:vertical_probe(target)) {
        float rebound=0.f;
        if (m_velocity.y < 0.0f) {
            m_on_ground = true;
            std::optional<Slime_Landing::Contact> soft_contact;
            if(!was_on_ground&&!wet.body_in_liquid){
                using Support=Slime_Landing::Support;
                soft_contact=Slime_Landing::contact(target.x,target.z,m_position.y,target.y,m_size.x*.5f,
                    [&](int x,int y,int z)->std::optional<Support>{
                        if(y<Config::world_min_y||y>Config::world_max_y)return {};
                        const auto chunk=chunk_manager.get_chunk_coords_for_world(x,y,z);
                        if(!chunk_manager.is_chunk_loaded(chunk.x,chunk.y,chunk.z))return {};
                        const auto block=chunk_manager.get_block_world(x,y,z);
                        if(block==Block_Types::Slime_Block)return Support::Slime;
                        if(block==Block_Types::Amber_Resin)return Support::Amber;
                        if(block==Hay_Bale::block)return Support::Hay;
                        if(Shallow_Contact::low_soil(block))return Support::Empty;
                        if(block==Snow_Layers::block&&Snow_Layers::collision_height(chunk_manager.get_block_meta_world(x,y,z))>0.f)return Support::Solid;
                        return get_block_props(block).is_solid?Support::Solid:Support::Empty;
                    },[&](float y){return !collides_at({target.x,y,target.z},chunk_manager);});
            }
            std::optional<float> bed_contact;
            if(!was_on_ground&&!wet.body_in_liquid&&!soft_contact){
                using Cell=Bed_Landing::Cell;
                bed_contact=Bed_Landing::surface(target.x,target.z,m_position.y,target.y,m_size.x*.5f,
                    [&](int x,int y,int z)->std::optional<Cell>{
                        const auto key=chunk_manager.get_chunk_coords_for_world(x,y,z);
                        if(!chunk_manager.is_chunk_loaded(key.x,key.y,key.z))return {};
                        const auto b=chunk_manager.get_loaded_block_world(x,y,z);
                        using Kind=Bed_Landing::Kind;
                        if(Bed_Mechanics::is_bed(b)){
                            const float surface=Bed_Collision::top(target,m_size.x*.5f,m_size.x*.5f,{x,y,z},
                                chunk_manager.get_block_meta_world(x,y,z));
                            return Cell{Kind::Bed,surface};
                        }
                        return Cell{get_block_props(b).is_solid?Kind::OtherSolid:Kind::Empty};
                    },[&](float y){
                        auto landing=glm::vec3(target.x,y,target.z);
                        return !Player_Axis_Collision::first_contact(m_position,landing,1,m_size.y,vertical_probe);
                    });
            }
            const auto shallow_contact=Shallow_Contact::surface(target.x,target.z,m_position.y,target.y,m_size.x*.5f,
                [&](int x,int y,int z)->std::optional<float>{
                    const auto b=Environment_Damage::resident_block(chunk_manager,x,y,z);
                    if(!b)return {};
                    return Shallow_Contact::height(*b,*b==Snow_Layers::block?chunk_manager.get_block_meta_world(x,y,z):0);
                },[&](float y){auto landing=glm::vec3(target.x,y,target.z);return !Player_Axis_Collision::first_contact(m_position,landing,1,m_size.y,vertical_probe);});
            if(shallow_contact&&(!bed_contact||*shallow_contact>*bed_contact)&&
               (!soft_contact||*shallow_contact>soft_contact->feet)){
                m_position.y=*shallow_contact+Shallow_Contact::epsilon;
                if(m_fall_damage_enabled&&!was_on_ground)apply_fall_damage(1.f);
            }else if(bed_contact){
                m_position.y=*bed_contact;
                if(m_fall_damage_enabled)apply_fall_damage(Bed_Landing::damage_scale);
                rebound=sneaking?0.f:Bed_Landing::rebound(m_velocity.y);
                m_fall_start_height=*bed_contact;
                m_on_ground=rebound<=0.f;
                if(std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO("[Bed Landing] feet="+std::to_string(*bed_contact)+" rebound="+std::to_string(rebound));
            }else if(soft_contact&&soft_contact->support==Slime_Landing::Support::Slime&&!sneaking){
                rebound=Slime_Landing::rebound(m_velocity.y);
                m_position.y=m_fall_start_height=soft_contact->feet;
                m_on_ground=rebound<=0.f;
                if(rebound>0.f&&std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO("[Slime Landing] Bounce upward "+std::to_string(rebound));
            }else if(m_fall_damage_enabled&&!was_on_ground){
                apply_fall_damage(soft_contact?Slime_Landing::damage_scale(soft_contact->support):1.f);
            }
        }
        m_velocity.y=rebound;
    } else {
        m_position.y = target.y;
        if(caught_web&&std::getenv("OPTICRAFT_CMDFILE")) LOG_INFO("[Cobweb] Arrested fall");
    }

    target = m_position;
    target.z += m_velocity.z * delta_time;
    if((m_fall_damage_enabled || blast.y!=0.f) &&
       !resident_sweep(target,support_depth,blast.y!=0.f?2:4)){
        m_velocity.z=0.f;m_ground_motion.y=0.f;
        m_impulse.z=0.f;
        m_blast_motion.y=0.f;
    } else if (Player_Axis_Collision::first_contact(m_position,target,2,m_size.x,
                   [&](glm::vec3 p){return motion_collision(p)||leaves_ground(p);})) {
        if (!try_step_up(target)) {
            target.z = m_position.z;
            m_velocity.z = 0.0f;m_ground_motion.y=0.f;
            m_impulse.z = 0.0f;
            m_blast_motion.y=0.f;
        }
    } else {
        m_position.z = target.z;
    }

    // Ходьба по земле тоже понемногу утомляет (0.01 за метр), бег — заметно сильнее (0.1, как в Minecraft).
    if (m_on_ground) {
        const float dx = m_position.x - frame_start_position.x;
        const float dz = m_position.z - frame_start_position.z;
        add_exhaustion(std::sqrt(dx * dx + dz * dz) *
            (sprinting ? Config::exhaustion_sprint_per_meter : Config::exhaustion_walk_per_meter));
    }

    // Сбрасываем ввод
    m_pending_input = {0.0f, 0.0f, false, false};
}

bool Player::cactus_pulse(float dt,const Chunk_Manager& chunks,bool enabled,bool sample_resting){
    const bool collision=m_cactus_collision;
    m_cactus_collision=false;
    if(!enabled||!is_alive()){m_cactus_cooldown=0.f;return false;}
    m_cactus_cooldown=std::max(0.f,m_cactus_cooldown-dt);
    if(m_cactus_cooldown>0.f)return false;
    if(!collision&&(!sample_resting||!Environment_Damage::cactus_body(chunks,m_position,m_size.x*.5f,m_size.y)))return false;
    m_cactus_cooldown=1.f;
    return true;
}

void Player::apply_impulse(const glm::vec3& direction, float speed) {
    if (speed <= 0.0f || glm::length(direction) < 0.001f) return;
    const glm::vec3 d = glm::normalize(direction);
    m_impulse += glm::vec3(d.x, 0.0f, d.z) * speed;
    m_velocity.y += d.y * speed;   // вертикальная часть — сразу в скорость (вверх или вниз)
    m_on_ground = false;
}

glm::vec3 Player::apply_blast_motion(glm::vec3 requested) noexcept {
    if(!is_alive()||m_is_flying||m_noclip||m_is_riding||m_airfoil_open||
       !Player_Blast_Motion::finite(requested))return {};
    const auto prior=m_blast_motion;
    m_blast_motion=Player_Blast_Motion::merge(prior,{requested.x,requested.z});
    const float up=Player_Blast_Motion::lift(m_velocity.y,requested.y);
    m_velocity.y+=up;
    if(up>0.f)m_on_ground=false;
    const auto added=m_blast_motion-prior;
    return {added.x,up,added.y};
}

void Player::move_flying_with_collision(float delta_time, const Chunk_Manager& chunk_manager) {
    // Оси по очереди, как при ходьбе: упёрся в блок — стоим по этой оси и гасим скорость
    // и импульс, поэтому полёт скользит вдоль стен и не проходит сквозь них.
    for (int axis = 0; axis < 3; ++axis) {
        const float step = m_velocity[axis] * delta_time;
        if (step == 0.0f) continue;
        glm::vec3 target = m_position;
        target[axis] += step;
        const bool resident=Player_Swept_Residency::ready(chunk_manager,m_position,target,m_size,0.f,
            [](glm::ivec3 p){Mesh_Trace::point("org_block",p,6);});
        if (!resident || Player_Axis_Collision::first_contact(m_position,target,axis,axis==1?m_size.y:m_size.x,
                             [&](glm::vec3 p){return collides_at(p,chunk_manager);})) {
            m_velocity[axis] = 0.0f;
            m_impulse[axis] = 0.0f;
        } else {
            m_position = target;
        }
    }
}

void Player::tick_breath(float delta_time, bool head_in_liquid,bool head_resident) {
    if(head_resident)m_head_underwater = head_in_liquid;
    // Воздух тратится и утопление бьёт только по правилам Survival (см. m_fall_damage_enabled).
    if (!m_fall_damage_enabled) {
        m_breath = Liquid_Physics::Breath{};
        return;
    }
    // Unknown terrain is neither air nor water. Do not replenish, drain
    // or trigger drowning until the head's exact voxel is resident.
    if(!head_resident)return;
    const int events = m_breath.tick_with_helmet(delta_time, head_in_liquid&&!m_effects.has(Status_Effect::Water_Breathing),
                                               Config::breath_max_seconds, m_deep_breath_level);
    for (int i = 0; i < events; ++i) {
        const int before=m_health;take_damage(static_cast<int>(Config::drown_damage));
        if(std::getenv("OPTICRAFT_CMDFILE"))try{LOG_INFO("[Player breath] Drown hp="+std::to_string(before)+","+std::to_string(m_health));}catch(...){}
    }
}

void Player::set_movement_input(const Input_Manager::Move_Input& input,
                                const glm::vec3& view_forward,
                                const glm::vec3& view_right) {
    m_pending_input = input;
    m_view_forward = view_forward;
    m_view_right = view_right;
}

bool Player::check_collision(const glm::vec3& new_pos, const Chunk_Manager& chunk_manager) const {
    return collides_at(new_pos, chunk_manager);
}

bool Player::collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const {
    constexpr float epsilon = 0.001f;
    const float half_width = m_size.x * 0.5f;

    const int min_x = static_cast<int>(std::floor(position.x - half_width + epsilon));
    const int max_x = static_cast<int>(std::floor(position.x + half_width - epsilon));
    const int min_y = static_cast<int>(std::floor(position.y + epsilon));
    const int max_y = static_cast<int>(std::floor(position.y + m_size.y - epsilon));
    const int min_z = static_cast<int>(std::floor(position.z - half_width + epsilon));
    const int max_z = static_cast<int>(std::floor(position.z + half_width - epsilon));

    const glm::vec3 pmin(position.x - half_width, position.y, position.z - half_width);
    const glm::vec3 pmax(position.x + half_width, position.y + m_size.y, position.z + half_width);
    for (int y = min_y; y <= max_y; ++y) {
        for (int z = min_z; z <= max_z; ++z) {
            for (int x = min_x; x <= max_x; ++x) {
                if (block_hits_box(x, y, z, pmin, pmax, chunk_manager)) {
                    return true;
                }
            }
        }
    }

    return false;
}

bool Player::block_hits_box(int x, int y, int z, const glm::vec3& pmin, const glm::vec3& pmax,
                            const Chunk_Manager& chunk_manager) const {
    const Block_Types type = chunk_manager.get_block_world(x, y, z);
    const Block_Properties& props = get_block_props(type);
    if(type==Block_Types::Soul_Sand)return Soul_Sand_Surface::overlaps(y,pmin.y,pmax.y);
    if(type==Snow_Layers::block){
        const float h=Snow_Layers::collision_height(chunk_manager.get_block_meta_world(x,y,z));
        return h>0.f&&pmin.y<float(y)+h-1.e-4f&&pmax.y>float(y)+1.e-4f;
    }
    if (!props.is_solid) return false;

    constexpr float eps = 1e-4f;
    if (props.shape == Block_Shape::None) {
        return true;
    }
    Shape_Box boxes[16];
    uint8_t shape_meta = chunk_manager.get_block_meta_world(x, y, z);
    if (props.shape == Block_Shape::Button && chunk_manager.get_block_world(x, y, z) == Block_Types::Button_Pressed)
        shape_meta |= Block_Meta::active_bit;
    if (props.shape == Block_Shape::Stairs) {
        static constexpr glm::ivec3 dirs[4] = {{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}};
        const uint8_t facing = static_cast<uint8_t>(shape_meta & 3u);
        const glm::ivec3 front = glm::ivec3(x, y, z) + dirs[facing];
        const glm::ivec3 back = glm::ivec3(x, y, z) - dirs[facing];
        const Block_Types front_type = chunk_manager.get_block_world(front.x, front.y, front.z);
        const Block_Types back_type = chunk_manager.get_block_world(back.x, back.y, back.z);
        const bool front_stairs = get_block_props(front_type).shape == Block_Shape::Stairs;
        const bool back_stairs = get_block_props(back_type).shape == Block_Shape::Stairs;
        shape_meta = stairs_effective_meta(shape_meta, front_stairs,
            chunk_manager.get_block_meta_world(front.x, front.y, front.z), back_stairs,
            chunk_manager.get_block_meta_world(back.x, back.y, back.z));
    }
    if (props.shape == Block_Shape::Fence || props.shape == Block_Shape::Wall || props.shape == Block_Shape::Pane) {
        const auto connected = [&](int ox, int oz) {
            const auto neighbor_type=chunk_manager.get_block_world(x+ox,y,z+oz);
                    const auto& neighbor=get_block_props(neighbor_type);
            return shapes_connect(props.shape, neighbor.shape,
                (neighbor.is_solid && !neighbor.is_transparent && neighbor.shape == Block_Shape::None)||
                        (props.shape==Block_Shape::Pane&&Glass_Panes::full_glass(neighbor_type)));
        };
        shape_meta = shape_connection_meta(props.shape, connected(0,-1), connected(1,0),
                                            connected(0,1), connected(-1,0));
    }
    if (props.shape == Block_Shape::Wire) {
        shape_meta = wire_shape_meta(shape_meta, glm::ivec3(x,y,z),
            [&](glm::ivec3 n){ return chunk_manager.get_block_world(n.x,n.y,n.z); },
            [&](glm::ivec3 n){ return chunk_manager.get_block_meta_world(n.x,n.y,n.z); });
    }
    const int count = shape_boxes(props.shape, shape_meta, boxes);
    const glm::vec3 cell(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
    for (int b = 0; b < count; ++b) {
        const glm::vec3 lo = cell + boxes[b].lo;
        const glm::vec3 hi = cell + boxes[b].hi;
        if (pmin.x < hi.x - eps && pmax.x > lo.x + eps &&
            pmin.y < hi.y - eps && pmax.y > lo.y + eps &&
            pmin.z < hi.z - eps && pmax.z > lo.z + eps) {
            return true;
        }
    }
    return false;
}

bool Player::is_solid_block_at(const glm::vec3& world_pos, const Chunk_Manager& chunk_manager) const {
    const int wx = static_cast<int>(std::floor(world_pos.x));
    const int wy = static_cast<int>(std::floor(world_pos.y));
    const int wz = static_cast<int>(std::floor(world_pos.z));
    Block_Types type = chunk_manager.get_block_world(wx, wy, wz);
    return get_block_props(type).is_solid;
}

bool Player::intersects_block_aabb(int block_x, int block_y, int block_z) const {
    const float half_width = m_size.x * 0.5f;
    const glm::vec3 player_min(m_position.x - half_width, m_position.y, m_position.z - half_width);
    const glm::vec3 player_max(m_position.x + half_width, m_position.y + m_size.y, m_position.z + half_width);
    const glm::vec3 block_min(static_cast<float>(block_x), static_cast<float>(block_y), static_cast<float>(block_z));
    const glm::vec3 block_max = block_min + glm::vec3(1.0f);

    return player_min.x < block_max.x && player_max.x > block_min.x &&
           player_min.y < block_max.y && player_max.y > block_min.y &&
           player_min.z < block_max.z && player_max.z > block_min.z;
}

void Player::update_crouch(const Chunk_Manager& chunk_manager) {
    const bool wants_crouch = m_pending_input.crouch;
    const float target_height = wants_crouch ? Config::player_crouch_height : m_standing_height;

    if (target_height < m_size.y) {
        // Уменьшать хитбокс всегда безопасно — ноги (position.y) не двигаются.
        m_size.y = target_height;
        m_is_crouching = true;
    } else if (target_height > m_size.y) {
        // Пытаемся встать — только если сверху не блок.
        const glm::vec3 expanded(m_size.x,target_height,m_size.z);
        const bool resident=!m_fall_damage_enabled ||
            Player_Swept_Residency::ready(chunk_manager,m_position,m_position,expanded,0.f,
                [](glm::ivec3 p){Mesh_Trace::point("org_block",p,7);});
        if (resident && would_fit_at_height(target_height, chunk_manager)) {
            m_size.y = target_height;
            m_is_crouching = wants_crouch;
        }
        // Иначе остаёмся присевшими ещё на кадр.
    }

    m_eye_height = m_standing_eye_height * (m_size.y / m_standing_height);
}

bool Player::would_fit_at_height(float height, const Chunk_Manager& chunk_manager) const {
    constexpr float epsilon = 0.001f;
    const float half_width = m_size.x * 0.5f;

    const int min_x = static_cast<int>(std::floor(m_position.x - half_width + epsilon));
    const int max_x = static_cast<int>(std::floor(m_position.x + half_width - epsilon));
    const int min_y = static_cast<int>(std::floor(m_position.y + epsilon));
    const int max_y = static_cast<int>(std::floor(m_position.y + height - epsilon));
    const int min_z = static_cast<int>(std::floor(m_position.z - half_width + epsilon));
    const int max_z = static_cast<int>(std::floor(m_position.z + half_width - epsilon));

    const glm::vec3 pmin(m_position.x - half_width, m_position.y, m_position.z - half_width);
    const glm::vec3 pmax(m_position.x + half_width, m_position.y + height, m_position.z + half_width);
    for (int y = min_y; y <= max_y; ++y) {
        for (int z = min_z; z <= max_z; ++z) {
            for (int x = min_x; x <= max_x; ++x) {
                if (block_hits_box(x, y, z, pmin, pmax, chunk_manager)) {
                    return false;
                }
            }
        }
    }
    return true;
}

void Player::take_damage(int amount) {
    take_damage_impl(amount,false);
}

void Player::set_celestial_equipment(bool sun_halo,bool moon_mantle,bool moon_amulet) noexcept {
    m_sun_halo=sun_halo;
    m_moon_mantle=moon_mantle;
    m_moon_amulet=moon_amulet;
    m_effects.set_equipment_fire_resistance(sun_halo);
    if (!sun_halo) m_halo_sprint=0.f;
}

void Player::set_thorn_crown(bool equipped,bool pay_transition) {
    if (equipped==m_thorn_crown) return;
    m_thorn_crown=equipped;
    m_crown_sprint=0.f;
    if (pay_transition) take_damage_impl(Thorn_Crown::transition_damage,true);
}

void Player::take_damage_impl(int amount,bool direct) {
    if (amount <= 0 || !is_alive()) return;
    const int hp_loss=direct?amount:m_absorption.pass_damage(
        std::max(1,int(std::lround(amount*m_effects.damage_factor()))));
    m_health=std::max(0,m_health-hp_loss);
    if(!m_health){
        m_absorption={};
        if(m_rescue_hook&&m_rescue_hook(m_rescue_ctx)){
            m_health=1;
            m_effects.clear();
            m_absorption={100u,4u,false};
            // Surviving and consuming the charm have already committed. An
            // optional timed effect must not invalidate that result on OOM.
            try {m_effects.apply(Status_Effect::Regeneration,40.f,1);}
            catch(const std::bad_alloc&) {}
        }
    }
    add_exhaustion(Config::exhaustion_damage);
}

void Player::heal(int amount) {
    if (amount <= 0) return;
    m_health = std::min(m_max_health, m_health + amount);
}

void Player::apply_fall_damage(float scale) {
    // Сниженная гравитация позволяет прыгать выше и делает удар о землю слабее.
    const float fall_distance = (m_fall_start_height - m_position.y)*(m_moon_amulet?.55f:1.f);
    if (fall_distance <= Config::fall_damage_safe_height) return;

    // Feather Falling: each level reduces fall damage by 12% (48% at level IV).
    const float reduction = 1.0f - static_cast<float>(m_feather_falling_level) * 0.12f;
    const int damage = static_cast<int>(std::floor(
        (fall_distance - Config::fall_damage_safe_height) * Config::fall_damage_per_block * reduction * scale));
    if(std::getenv("OPTICRAFT_CMDFILE"))
        LOG_INFO("[Fall Landing] damage "+std::to_string(damage)+" scale "+std::to_string(scale));
    if (damage > 0) take_damage(damage);
}

void Player::respawn(const glm::vec3& position) {
    reset_cactus_contact();m_ground_motion={};
    m_position = position;
    m_velocity = glm::vec3(0.0f);
    m_health = m_max_health;
    clear_consumable_effects();
    m_fall_start_height = position.y;
    // После смерти голод тоже начинается заново.
    m_food_level = Config::player_max_food;
    m_saturation = Config::player_initial_saturation;
    m_exhaustion = 0.0f;
    m_hunger_regen_timer = 0.0f;
    m_heal_fraction = 0.0f;
    m_starvation_timer = 0.0f;
    m_impulse = glm::vec3(0.0f);
    m_blast_motion={};
    m_breath = Liquid_Physics::Breath{};
}

void Player::add_exhaustion(float amount) {
    if (!m_hunger_enabled || amount <= 0.0f) return;
    if (m_sun_halo) amount *= 1.35f;
    m_exhaustion += amount;
}

bool Player::eat_item(Block_Types type,int food_points,float saturation) {
    const bool golden=Golden_Food::can_eat_when_full(type);
    if(!is_alive()||food_points<=0||(!golden&&type!=Block_Types::Chorus_Fruit&&!can_eat()))return false;
    if(golden){
        const bool enhanced=type==Block_Types::Enchanted_Golden_Apple;
        auto effects=m_effects;
        effects.apply(Status_Effect::Regeneration,enhanced?20.f:5.f,1);
        if(enhanced){
            effects.apply(Status_Effect::Resistance,300.f,0);
            effects.apply(Status_Effect::Fire_Resistance,300.f,0);
        }
        m_effects=std::move(effects); // all potentially allocating work is complete
        m_absorption.grant(enhanced);
    }else if(type==Puffer_Fish::item){
        auto effects=m_effects;
        effects.apply(Status_Effect::Poison,Puffer_Fish::poison_seconds,Puffer_Fish::poison_amp);
        effects.apply(Status_Effect::Hunger,Puffer_Fish::hunger_seconds,Puffer_Fish::hunger_amp);
        m_effects=std::move(effects);
    }else if(type==Poisonous_Potato::item){
        static thread_local std::mt19937 rng(std::random_device{}());
        auto staged=rng;
        if(Poisonous_Potato::poisons(std::uniform_int_distribution<int>(0,99)(staged))){
            auto effects=m_effects;
            effects.apply(Status_Effect::Poison,Poisonous_Potato::poison_seconds,0);
            m_effects=std::move(effects);
        }
        rng=staged;
    }else if(type==Block_Types::Spider_Eye){
        auto effects=m_effects;
        effects.apply(Status_Effect::Poison,Food_Risk::spider_eye_poison_seconds,0);
        m_effects=std::move(effects);
    }else if(type==Block_Types::Raw_Chicken||type==Block_Types::Rotten_Flesh){
        static thread_local std::mt19937 rng(std::random_device{}());
        auto staged=rng;
        const auto roll=std::uniform_int_distribution<int>(0,99)(staged);
        if(type==Block_Types::Raw_Chicken?Food_Risk::chicken_hunger(roll):Rotten_Flesh::causes_hunger(roll)){
            auto effects=m_effects;
            effects.apply(Status_Effect::Hunger,type==Block_Types::Raw_Chicken?Food_Risk::chicken_hunger_seconds:Rotten_Flesh::hunger_seconds,0);
            m_effects=std::move(effects);
        }
        rng=staged;
    }
    eat(food_points,saturation);
    return true;
}

void Player::eat(int food_points, float saturation) {
    m_food_level = std::min(Config::player_max_food, m_food_level + std::max(0, food_points));
    m_saturation = std::min(static_cast<float>(m_food_level), m_saturation + std::max(0.0f, saturation));
}

void Player::update_hunger(float delta_time,int difficulty,bool natural_regeneration) {
    if (!m_hunger_enabled || !is_alive()) {m_peaceful_recovery.reset();return;}
    if(Difficulty_Rules::is_peaceful(difficulty)){
        m_exhaustion=0.f;m_starvation_timer=0.f;m_hunger_regen_timer=0.f;m_heal_fraction=0.f;
        if(!natural_regeneration){m_peaceful_recovery.reset();return;}
        const auto recovery=m_peaceful_recovery.step(delta_time,Config::player_max_food-m_food_level,m_max_health-m_health);
        m_food_level+=recovery.food;
        if(recovery.health)heal(recovery.health);
        return;
    }
    m_peaceful_recovery.reset();

    // 1) Истощение -> сначала тратится насыщение, потом сама еда.
    while (m_exhaustion >= Config::hunger_exhaustion_threshold) {
        m_exhaustion -= Config::hunger_exhaustion_threshold;
        if (m_saturation > 0.0f) {
            m_saturation = std::max(0.0f, m_saturation - 1.0f);
        } else {
            m_food_level = std::max(0, m_food_level - 1);
        }
    }
    // Насыщение не может превышать текущую еду (иначе после голода осталась бы "невидимая" сытость).
    m_saturation = std::min(m_saturation, static_cast<float>(m_food_level));

    // 2) Естественное лечение зависит от сытости (см. Config::hunger_*):
    //    полная еда + насыщение -> быстро, еда >= порога -> медленно, иначе не лечимся.
    const bool wounded = m_health < m_max_health;
    const bool fast_regen = m_food_level >= Config::player_max_food && m_saturation > 0.0f;
    const bool slow_regen = !fast_regen && m_food_level >= Config::hunger_regen_min_food;
    if (natural_regeneration && wounded && (fast_regen || slow_regen)) {
        const float interval = fast_regen ? Config::hunger_fast_regen_interval : Config::hunger_regen_interval;
        m_hunger_regen_timer += delta_time;
        if (m_hunger_regen_timer >= interval) {
            m_hunger_regen_timer = 0.0f;
            if (fast_regen) {
                const float spent = std::min(m_saturation, Config::hunger_fast_regen_cap);
                m_heal_fraction += spent / Config::hunger_fast_regen_cap;
                add_exhaustion(spent);
            } else {
                m_heal_fraction += 1.0f;
                add_exhaustion(Config::exhaustion_regen);
            }
            const int whole = static_cast<int>(m_heal_fraction);
            if (whole > 0) {
                m_heal_fraction -= static_cast<float>(whole);
                heal(whole);
            }
        }
    } else {
        m_hunger_regen_timer = 0.0f;
        if (!wounded) m_heal_fraction = 0.0f;
    }

    // 3) Полностью голоден — раз в интервал 1 HP урона (нижний порог определяется сложностью).
    if (m_food_level <= 0) {
        m_starvation_timer += delta_time;
        if (m_starvation_timer >= Config::starvation_interval) {
            m_starvation_timer = 0.0f;
            if (m_health > Difficulty_Rules::starvation_floor(difficulty)) {
                take_damage(1);
            }
        }
    } else {
        m_starvation_timer = 0.0f;
    }
}
