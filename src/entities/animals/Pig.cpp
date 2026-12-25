#include "physics/Surface_Drag.h"
#include "world/transport/Boat_Growth.h"
#include "utils/logging/Logger.h"
#include <cstdlib>
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Physics.h"
#include "utils/configs/Config_Player.h"
#include "entities/animals/Pig.h"
#include "world/chunks/Chunk_Manager.h"
#include "physics/Mob_Fall_World.h"
#include "physics/Mob_Web_Contact.h"
#include "world/blocks/Block_Types.h"
#include <cmath>
#include <algorithm>
#include <glm/trigonometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

Pig::Pig(std::string name, const glm::vec3& spawn_position)
    : m_ai(std::move(name))
    , m_rng(std::random_device{}()) {
    m_mob.set_position(spawn_position);
}

bool Pig::load_model(const std::string& glb_path) {
    if(!m_mob.load(glb_path))return false;
    m_saddle_body_joint=m_mob.bone_index("Body");
    return true;
}

void Pig::set_saddled(bool value) noexcept {
    if(!value)stop_ride_boost();
    m_saddled=value;
    if(!value||m_saddle_visual)return;
    // Equipment ownership does not depend on a client visual asset.
    try{
        auto view=std::make_unique<Mob>();
        if(view->load("assets/mobs/pig_saddle.glb"))m_saddle_visual=std::move(view);
    }catch(const std::bad_alloc&){}
    catch(...){} // a missing visual must never duplicate or destroy a real saddle
}

bool Pig::rider_clear_at(glm::vec3 pig_feet,const Chunk_Manager& chunks) const {
    for(const float coordinate:{pig_feet.x,pig_feet.y,pig_feet.z})
        if(!std::isfinite(coordinate)||std::abs(coordinate)>16'000'000.f)return false;
    const auto seat=Pig_Ride::seat_at(pig_feet);
    constexpr float epsilon=.001f;
    constexpr float width=std::max(Config::pig_width,Config::player_width)*.5f;
    const auto lo=glm::ivec3(glm::floor(pig_feet-glm::vec3(width-epsilon,-epsilon,width-epsilon)));
    const auto hi=glm::ivec3(glm::floor(seat+glm::vec3(width-epsilon,Config::player_height-epsilon,width-epsilon)));
    for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
        const auto key=chunks.get_chunk_coords_for_world(x,y,z);
        if(!chunks.is_chunk_loaded(key.x,key.y,key.z)||
           Bed_Collision::solid(chunks,x,y,z,pig_feet,width,width,seat.y-pig_feet.y+Config::player_height))return false;
    }
    return true;
}

bool Pig::ready_ride_boost(const Chunk_Manager& chunks) const {
    if(!m_saddled||is_baby()||is_dying()||!m_on_ground||leash)return false;
    const auto at=get_position();
    if(!rider_clear_at(at,chunks))return false;
    const auto wet=Liquid_Physics::sample(chunks,at,Config::pig_height);
    return wet.head_resident&&!wet.body_in_liquid;
}

void Pig::pick_new_walk_direction() {
    std::uniform_real_distribution<float> angle_dist(0.0f, 6.2831853f); // 2*pi
    const float angle = angle_dist(m_rng);
    m_walk_direction = glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
    m_wander_target = m_mob.get_position() + m_walk_direction * 7.0f;
    // Ориентация модели "лицом по курсу" — приблизительно: зависит от того,
    // в какую сторону смотрит модель в Blender (+Z/-Z), поэтому чисто
    // косметическая деталь, а не что-то, на что стоит полагаться геймплейно.
    m_mob.set_yaw_degrees(glm::degrees(std::atan2(m_walk_direction.x, m_walk_direction.z)));
}

const char* Pig::animation_name_for_state(Pig_State state) {
    switch (state) {
        case Pig_State::Eating:   return "Eat";
        case Pig_State::Sleeping: return "Sleep";
        case Pig_State::Walking:  return "Walk";
        case Pig_State::Happy:    return "Happy";
        default:                  return "Idle"; // Idle/Hungry/Sleepy — всё ещё "просто стоит"
    }
}

bool Pig::collides_at(const glm::vec3& position, const Chunk_Manager& chunk_manager) const {
    constexpr float epsilon = 0.001f;
    const float half_width = Config::pig_width * 0.5f;

    const int min_x = static_cast<int>(std::floor(position.x - half_width + epsilon));
    const int max_x = static_cast<int>(std::floor(position.x + half_width - epsilon));
    const int min_y = static_cast<int>(std::floor(position.y + epsilon));
    const int max_y = static_cast<int>(std::floor(position.y + Config::pig_height - epsilon));
    const int min_z = static_cast<int>(std::floor(position.z - half_width + epsilon));
    const int max_z = static_cast<int>(std::floor(position.z + half_width - epsilon));

    for (int y = min_y; y <= max_y; ++y) {
        for (int z = min_z; z <= max_z; ++z) {
            for (int x = min_x; x <= max_x; ++x) {
                if (Bed_Collision::solid(chunk_manager,x,y,z,position,half_width,half_width,Config::pig_height)) {
                    return true;
                }
            }
        }
    }
    return false;
}

namespace {
    // Запас вокруг хитбокса, блоков: как в Minecraft, луч по мобу чуть прощает (там 0.1).
    constexpr float k_hitbox_margin = 0.1f;
}

// Хитбокс для ПОПАДАНИЯ ЛУЧОМ строится по реальной геометрии модели (то, что игрок видит и в
// что целится), повёрнутой по yaw свиньи. Коллизия с миром — отдельно и берётся из Config
// (pig_width/pig_height): модель может быть длиннее, чем она широка, а квадратный AABB 0.6x0.6
// не покрывал бы ни голову, ни зад — из-за этого часть ударов «проходила сквозь свинью».
void Pig::compute_hitbox(glm::vec3& out_min, glm::vec3& out_max) const {
    const glm::vec3& p = m_mob.get_position();
    const float half = Config::pig_width * 0.5f;
    // Запасной вариант, если модель не загрузилась: габариты коллизии.
    out_min = glm::vec3(p.x - half, p.y, p.z - half);
    out_max = glm::vec3(p.x + half, p.y + Config::pig_height, p.z + half);

    glm::vec3 lo, hi;
    if (!m_mob.get_local_bounds(lo, hi)) {
        out_min -= glm::vec3(k_hitbox_margin);
        out_max += glm::vec3(k_hitbox_margin);
        return;
    }

    const float scale = m_mob.get_scale();
    const glm::mat4 rot = glm::rotate(glm::mat4(1.0f), glm::radians(m_mob.get_yaw_degrees()), glm::vec3(0.0f, 1.0f, 0.0f));
    glm::vec3 wmin(1e30f), wmax(-1e30f);
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 corner((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
        const glm::vec3 w = glm::vec3(rot * glm::vec4(corner * scale, 1.0f)) + p;
        wmin = glm::min(wmin, w);
        wmax = glm::max(wmax, w);
    }
    // Только то, что реально нарисовано (+ запас): иначе по воздуху под «парящим» телом модели
    // (тело pig.glb висит на ~1 блок выше ног) можно было бы бить.
    out_min = wmin - glm::vec3(k_hitbox_margin);
    out_max = wmax + glm::vec3(k_hitbox_margin);
}

glm::vec3 Pig::get_hitbox_min() const {
    glm::vec3 lo, hi;
    compute_hitbox(lo, hi);
    return lo;
}

glm::vec3 Pig::get_hitbox_max() const {
    glm::vec3 lo, hi;
    compute_hitbox(lo, hi);
    return hi;
}

bool Pig::take_drowning_damage(float amount,Death_Admission admission) {
    if (m_dying || amount <= 0.0f) return false;
    amount*=m_effects.damage_factor();
    if(m_health-amount<=0.f&&!admission())return false;
    m_health -= amount;
    m_hurt_flash_timer = 0.4f;
    if (m_health <= 0.0f) {
        m_dying = true;
        m_death_timer = 0.0f;
        m_knockback = glm::vec3(0.0f);
        return true;
    }
    return false;
}

bool Pig::take_damage(float amount, const glm::vec3& attacker_position, Death_Admission admission) {
    if (m_dying || amount <= 0.0f || m_invulnerable_timer > 0.0f) return false;

    amount*=m_effects.damage_factor();
    if (m_health - amount <= 0.f && !admission()) return false;
    m_health -= amount;
    m_invulnerable_timer = Config::pig_invulnerable_seconds;
    m_hurt_flash_timer = 0.4f;

    // Направление ОТ игрока по горизонтали: и отбрасывание, и бегство идут туда.
    glm::vec3 away = m_mob.get_position() - attacker_position;
    away.y = 0.0f;
    if (glm::length(away) < 0.001f) away = glm::vec3(1.0f, 0.0f, 0.0f);
    away = glm::normalize(away);

    m_knockback = away * 5.0f;
    m_vertical_velocity = 4.0f; // небольшой подскок при ударе
    m_on_ground = false;

    if (m_health <= 0.0f) {
        m_dying = true;
        m_death_timer = 0.0f;
        m_knockback = glm::vec3(0.0f);
        return true;
    }

    m_panic_timer = Config::pig_panic_seconds;
    m_walk_direction = away;
    m_panic_target = m_mob.get_position() + away * 12.0f;
    m_mob.set_yaw_degrees(glm::degrees(std::atan2(away.x, away.z)));
    if (m_mob.has_animation("Walk")) m_mob.play_animation("Walk");
    return false;
}

void Pig::seek_towards(const glm::vec3& target) {
    glm::vec3 d = target - m_mob.get_position();
    d.y = 0.0f;
    if (glm::length(d) < 0.05f) return;
    m_seek_dir = glm::normalize(d);
    m_seek_target = target;
    if (m_seek_timer <= 0.0f && m_mob.has_animation("Walk")) m_mob.play_animation("Walk");
    m_seek_timer = 0.3f;
    m_mob.set_yaw_degrees(glm::degrees(std::atan2(m_seek_dir.x, m_seek_dir.z)));
}

bool Pig::seat_in_boat(uint64_t id,glm::vec3 feet,float yaw,bool rail_cart)noexcept{
    if(!m_mob.set_cart_quadruped_pose(rail_cart))return false;
    if(m_boat_id!=id){
        m_navigation_agent.reset();m_knockback={};m_vertical_velocity=0.f;m_fall.clear();m_seek_timer=0.f;
        stop_ride_boost();
    }
    m_boat_id=id;m_mob.set_position(feet);m_mob.set_yaw_degrees(yaw);m_on_ground=false;return true;
}
void Pig::leave_boat(glm::vec3 feet)noexcept{
    m_mob.set_cart_quadruped_pose(false);m_boat_id=0;m_mob.set_position(feet);m_navigation_agent.reset();m_knockback={};
    m_vertical_velocity=0.f;m_fall.clear();m_on_ground=false;m_seek_timer=0.f;
}
void Pig::update(float delta_time, const Chunk_Manager& chunk_manager, Mob_Nav::System* nav,
                 const Pig_Ride::Input& ride,bool defer_motion_death) {
    m_motion_death.begin(defer_motion_death);
    const bool mounted=ride.mounted&&m_saddled&&!is_baby();
    const bool was_mounted=m_was_mounted;
    m_was_mounted=mounted;
    const int regen_ticks = m_effects.update(delta_time);
    if (!m_dying && regen_ticks > 0) m_health = std::min(Config::pig_max_health, m_health + static_cast<float>(regen_ticks));
    if(const int poison=m_effects.take_poison_ticks();!m_dying&&poison>0&&m_health>1.f)m_health=std::max(1.f,m_health-float(poison));
    m_breeding.update(delta_time);
    if(m_boat_id&&!Boat_Growth::model_can_expand(m_mob,Config::pig_width,Config::pig_height,m_breeding.size_factor(),chunk_manager))
        Boat_Growth::freeze_at_visible_size(m_breeding,m_mob.get_scale());
    m_mob.set_scale(m_breeding.size_factor());
    const bool was_seeking = m_seek_timer > 0.0f;
    m_seek_timer = std::max(0.0f, m_seek_timer - delta_time);
    if (was_seeking && m_seek_timer <= 0.0f && !m_dying) {
        const char* animation = animation_name_for_state(m_ai.get_state());
        if (m_mob.has_animation(animation)) m_mob.play_animation(animation);
    }

    if (m_dying) {
        stop_ride_boost();
        // Падение на бок за ~75% анимации, остальное лежит; не двигается и не думает.
        m_death_timer += delta_time;
        const float fall_t = std::clamp(m_death_timer / (Config::pig_death_seconds * 0.75f), 0.0f, 1.0f);
        m_mob.set_roll_pivot_height(Config::pig_width * 0.5f);
        m_mob.set_roll_degrees(90.0f * fall_t * fall_t);
        m_mob.set_hurt_flash(0.8f);
        m_mob.update(delta_time);
        return;
    }

    m_invulnerable_timer = std::max(0.0f, m_invulnerable_timer - delta_time);
    m_hurt_flash_timer = std::max(0.0f, m_hurt_flash_timer - delta_time);
    const bool was_panicking = m_panic_timer > 0.0f;
    m_panic_timer = std::max(0.0f, m_panic_timer - delta_time);
    if (was_panicking && m_panic_timer <= 0.0f) {
        // Паника кончилась: возвращаем анимацию, соответствующую текущему состоянию ИИ (иначе
        // свинья осталась бы стоять с бегущими ногами до следующей смены состояния).
        const char* animation = animation_name_for_state(m_ai.get_state());
        if (m_mob.has_animation(animation)) m_mob.play_animation(animation);
    }
    m_mob.set_hurt_flash(m_hurt_flash_timer / 0.4f);
    if(m_boat_id){
        m_knockback={};m_vertical_velocity=0.f;m_fall.clear();m_navigation_agent.reset();
        if(m_mob.has_animation("Idle"))m_mob.play_animation("Idle");
        m_mob.update(delta_time);return;
    }

    if(!mounted)m_ai.update(delta_time);

    const Pig_State state = m_ai.get_state();
    if (!mounted&&(state != m_last_applied_state||was_mounted)) {
        m_last_applied_state = state;
        if (state == Pig_State::Walking) pick_new_walk_direction();

        // Испуганная свинья бежит, что бы там ни решил ИИ, — анимация ходьбы не сбивается.
        const char* animation = m_panic_timer > 0.0f ? "Walk" : animation_name_for_state(state);
        if (m_mob.has_animation(animation)) m_mob.play_animation(animation);
    }

    glm::vec3 position = m_mob.get_position();

    // Вода: свинья плавает (всплывает), воздух тратится, пока голова под водой.
    const Liquid_Physics::Sample wet = Liquid_Physics::sample(chunk_manager, position, Config::pig_height);
    if(wet.body_in_liquid)m_fall.clear();
    else if(!m_on_ground)Mob_Fall::observe_world(m_fall,chunk_manager,position,Config::pig_height,false);
    else m_fall.observe(position.y);
    if (const int events = m_breath.tick_resident(delta_time, wet.head_resident, wet.head_in_liquid&&!m_effects.has(Status_Effect::Water_Breathing), Config::breath_max_seconds)) {
        m_motion_death.damage(*this,static_cast<float>(events) * Config::drown_damage);
        if(m_dying||m_motion_death.pending())return;
    }

    // Гравитация — та же схема, что и у игрока (Player::update): скорость копится
    // каждый кадр, ось падения проверяется отдельно от горизонтального движения,
    // чтобы свинья аккуратно останавливалась на первом блоке под ногами, а не
    // проваливалась сквозь пол/потолок при диагональном движении.
    if (wet.body_in_liquid) {
        m_vertical_velocity = Liquid_Physics::swim_vertical_velocity(wet, true, false, m_vertical_velocity, delta_time);
    } else {
        m_vertical_velocity = std::max(Config::mob_max_fall_speed,
                                        m_vertical_velocity + Config::mob_gravity * delta_time);
    }

    // Горизонтальное движение: испуганная свинья бежит быстрее и не останавливается, обычная —
    // только в состоянии Walking; поверх всего накладывается затухающее отбрасывание.
    const bool panicking = m_panic_timer > 0.0f && !m_lead_goal;
    glm::vec3 horizontal_velocity = m_knockback;
    const bool seeking = !panicking && (m_lead_goal?Animal_Lead::pull(position,*m_lead_goal):m_seek_timer>0.f);
    bool nav_jump = false;
    const bool roaming = !m_lead_goal && state == Pig_State::Walking;
    const auto boost=m_ride_boost.advance(mounted&&ride.guided&&m_on_ground&&!wet.body_in_liquid);
    const auto drive=(mounted?Pig_Ride::guidance(ride):glm::vec3(0.f))*boost.scale;
    const bool driven=glm::dot(drive,drive)>0.f;
    if(mounted){
        m_navigation_agent.reset();
        horizontal_velocity+=drive;
        if(driven)
            m_mob.set_yaw_degrees(glm::degrees(std::atan2(drive.x,drive.z)));
    } else if (nav && (panicking || seeking || roaming)) {
        glm::vec3 goal = panicking ? m_panic_target : (seeking ? m_lead_goal.value_or(m_seek_target) : m_wander_target);
        if (panicking && glm::length(glm::vec2(goal.x-position.x,goal.z-position.z))<2.5f) {
            m_panic_target = position + m_walk_direction * 10.0f;
            goal = m_panic_target;
        }
        const auto steer = m_navigation_agent.steer(*nav,chunk_manager,delta_time,position,goal,
                                                     Config::pig_width,Config::pig_height,Mob_Nav::Travel::Ground,
                                                     panicking ? 0 : (seeking ? 2 : 4));
        nav_jump = steer.jump;
        const float speed = panicking ? Config::pig_panic_speed :
                            (seeking ? Config::pig_walk_speed*1.8f : Config::pig_walk_speed);
        horizontal_velocity += steer.direction * speed;
        if (glm::length(steer.direction)>0.05f)
            m_mob.set_yaw_degrees(glm::degrees(std::atan2(steer.direction.x,steer.direction.z)));
    } else {
        m_navigation_agent.reset();
        if (panicking) horizontal_velocity += m_walk_direction * Config::pig_panic_speed;
        else if (seeking) horizontal_velocity += m_seek_dir * Config::pig_walk_speed * 1.8f;
        else if (roaming) horizontal_velocity += m_walk_direction * Config::pig_walk_speed;
    }
    m_knockback *= std::exp(-6.0f * delta_time);
    if (glm::length(m_knockback) < 0.05f) m_knockback = glm::vec3(0.0f);
    // В воде замедляется и сносится течением.
    horizontal_velocity = horizontal_velocity * Liquid_Physics::horizontal_drag(wet) * m_effects.speed_factor() * Surface_Drag::moving(chunk_manager,position,m_on_ground,horizontal_velocity) + wet.flow;
    horizontal_velocity*=Mob_Web_Contact::horizontal_factor(chunk_manager,position,Config::pig_height);

    if(mounted){
        // Check the full pig+rider height in loaded chunks for every swept
        // horizontal and vertical increment. Keep intentional drive separate
        // from normal water flow, gravity and combat knockback.
        const float dt=std::clamp(delta_time,0.f,.125f);
        const glm::vec3 delta=horizontal_velocity*dt;
        const glm::vec3 start=position;
        const auto clear=[&](glm::vec3 feet){return rider_clear_at(feet,chunk_manager);};
        const auto normal_support=[&](glm::vec3 raised){
            constexpr float half=Config::pig_width*.5f-.001f;
            const int y=int(std::floor(raised.y-.01f));
            for(int z=int(std::floor(raised.z-half));z<=int(std::floor(raised.z+half));++z)
                for(int x=int(std::floor(raised.x-half));x<=int(std::floor(raised.x+half));++x){
                    const auto key=chunk_manager.get_chunk_coords_for_world(x,y,z);
                    if(!chunk_manager.is_chunk_loaded(key.x,key.y,key.z))continue;
                    const auto& props=get_block_props(chunk_manager.get_block_world(x,y,z));
                    if(props.is_solid&&props.shape==Block_Shape::None)return true;
                }
            return false;
        };
        const auto steps=std::max(1,int(std::ceil(std::max(std::abs(delta.x),std::abs(delta.z))/Pig_Ride::max_step)));
        bool stepped=false;
        for(int i=0;i<steps;++i)for(int axis:{0,2}){
            const float amount=delta[axis]/float(steps);
            if(amount==0.f)continue;
            auto wanted=position;wanted[axis]+=amount;
            if(clear(wanted)){position=wanted;continue;}
            if(stepped||!m_on_ground||wet.body_in_liquid||!driven)continue;
            // Settle onto the exact upper voxel plane rather than preserving
            // the tiny gap left by the downward sweep on the previous floor.
            const float step_y=std::floor(position.y+.015f)+1.f;
            auto raised_here=position;raised_here.y=step_y;
            auto raised_wanted=wanted;raised_wanted.y=step_y;
            if(clear(raised_here)&&clear(raised_wanted)&&normal_support(raised_wanted)){
                position=raised_wanted;stepped=true;m_vertical_velocity=0.f;m_fall.clear();
            }
        }
        if(!stepped){
            const float rise=Mob_Web_Contact::vertical_delta(chunk_manager,position,Config::pig_height,dt,m_vertical_velocity,m_fall);
            const int vertical_steps=std::max(1,int(std::ceil(std::abs(rise)/Pig_Ride::max_step)));
            for(int i=0;i<vertical_steps&&rise!=0.f;++i){
                const auto wanted=position+glm::vec3(0.f,rise/float(vertical_steps),0.f);
                if(rise<0.f&&!m_on_ground){
                    const auto hit=Mob_Fall::world_contact(chunk_manager,position,wanted.y,Config::pig_width*.5f,
                        [&](float y){return clear({position.x,y,position.z});});
                    if(hit){
                        position.y=hit->surface+Mob_Fall::epsilon;m_mob.set_position(position);
                        const auto impact=Mob_Fall::impact(m_fall,chunk_manager,*hit,position,Config::pig_height,m_vertical_velocity,wet.body_in_liquid,!is_baby());
                        m_vertical_velocity=impact.rebound;m_on_ground=impact.rebound<=0.f;
                        if(impact.damage>0)m_motion_death.damage(*this,float(impact.damage));
                        if(m_dying||m_motion_death.pending()){stop_ride_boost();return;}
                        break;
                    }
                }
                if(!clear(wanted)){
                    m_on_ground=rise<0.f;m_vertical_velocity=0.f;
                    if(rise<0.f)m_fall.clear();break;
                }
                position=wanted;m_on_ground=false;
                Mob_Fall::observe_world(m_fall,chunk_manager,position,Config::pig_height,false);
            }
        }
        const auto moved=glm::vec2(position.x-start.x,position.z-start.z);
        if((boost.cancelled||boost.tick==1||(boost.tick&&boost.tick%20u==0u))&&std::getenv("OPTICRAFT_CMDFILE")){
            try{
                if(boost.cancelled)LOG_INFO("[Pig boost] Cancelled");
                else{
                    LOG_INFO("[Pig boost] Tick n="+std::to_string(boost.tick)+
                        " speed="+std::to_string(dt>0.f?glm::length(moved)/dt:0.f)+
                        " x="+std::to_string(position.x)+" y="+std::to_string(position.y)+" z="+std::to_string(position.z));
                    if(boost.ended)LOG_INFO("[Pig boost] Complete");
                }
            }catch(const std::bad_alloc&){}
        }
        const char* animation=glm::dot(moved,moved)>1.e-6f?"Walk":"Idle";
        if(m_mob.has_animation(animation))m_mob.play_animation(animation);
        m_mob.set_position(position);
        m_mob.update(delta_time);
        return;
    }

    bool blocked = false;
    glm::vec3 target = position;
    target.x += horizontal_velocity.x * delta_time;
    if (!collides_at(target, chunk_manager)) {
        position.x = target.x;
    } else if (std::abs(horizontal_velocity.x) > 0.01f) {
        blocked = true;
    }

    target = position;
    target.z += horizontal_velocity.z * delta_time;
    if (!collides_at(target, chunk_manager)) {
        position.z = target.z;
    } else if (std::abs(horizontal_velocity.z) > 0.01f) {
        blocked = true;
    }

    // Убегая, свинья перепрыгивает уступ в один блок, а не упирается в него.
    if ((panicking || seeking || roaming) && (blocked || nav_jump) && m_on_ground) {
        m_vertical_velocity = 7.0f*m_effects.jump_factor();
        m_on_ground = false;
    }

    target = position;
    target.y += Mob_Web_Contact::vertical_delta(chunk_manager,position,Config::pig_height,delta_time,m_vertical_velocity,m_fall);
    std::optional<Mob_Fall::Contact> landing;
    if(!m_on_ground&&m_vertical_velocity<0.f)
        landing=Mob_Fall::world_contact(chunk_manager,position,target.y,Config::pig_width*.5f,
            [&](float y){return Mob_Fall::clear_body(chunk_manager,{position.x,y,position.z},Config::pig_width*.5f,Config::pig_height);});
    if(landing){
        position.y=landing->surface+Mob_Fall::epsilon;m_mob.set_position(position);
        const auto impact=Mob_Fall::impact(m_fall,chunk_manager,*landing,position,Config::pig_height,m_vertical_velocity,wet.body_in_liquid,!is_baby());
        m_vertical_velocity=impact.rebound;m_on_ground=impact.rebound<=0.f;
        if(impact.damage>0)m_motion_death.damage(*this,float(impact.damage));
        if(m_dying||m_motion_death.pending()){stop_ride_boost();return;}
    }else if (collides_at(target, chunk_manager)) {
        if (m_vertical_velocity < 0.0f) {m_on_ground=true;m_fall.clear();}
        m_vertical_velocity = 0.0f;
    } else {
        position.y = target.y;
        m_on_ground = false;
        Mob_Fall::observe_world(m_fall,chunk_manager,position,Config::pig_height,false);
    }

    m_mob.set_position(position);
    m_mob.update(delta_time);
}

void Pig::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient_intensity) const {
    m_mob.render(shader, view, projection, ambient_intensity);
    if(!m_saddled||!m_saddle_visual)return;
    glm::mat4 body(1.f);
    if(!m_mob.sample_joint_transforms({&m_saddle_body_joint,1},m_mob.animation_time(),get_position(),
                                    m_mob.get_yaw_degrees(),{&body,1})){
        body=glm::translate(body,get_position());
        body=glm::rotate(body,glm::radians(m_mob.get_yaw_degrees()),glm::vec3(0.f,1.f,0.f));
        const glm::vec3 pivot(0.f,Config::pig_width*.5f,0.f);
        body=glm::translate(body,pivot);
        body=glm::rotate(body,glm::radians(m_mob.roll_degrees()),glm::vec3(0.f,0.f,1.f));
        body=glm::translate(body,-pivot);
        body=glm::scale(body,glm::vec3(m_mob.get_scale()));
        body=glm::translate(body,glm::vec3(0.f,.8125f,-.125f));
    }
    m_saddle_visual->render_at(shader,view,projection,ambient_intensity,body,"",0.f);
}

void Pig::on_nearby_threat(const glm::vec3& attacker, bool witnessed_kill) {
    if (m_dying) return;
    const glm::vec3 to = glm::vec3(m_mob.get_position().x - attacker.x, 0.0f, m_mob.get_position().z - attacker.z);
    if (glm::dot(to, to) < 0.001f) return;
    m_walk_direction = glm::normalize(to);
    m_panic_target = m_mob.get_position() + m_walk_direction * (witnessed_kill ? 16.0f : 10.0f);
    m_panic_timer = std::max(m_panic_timer, witnessed_kill ? Config::pig_panic_seconds * 1.8f : 1.4f);
    m_seek_timer = 0.0f;
    m_mob.set_yaw_degrees(glm::degrees(std::atan2(m_walk_direction.x, m_walk_direction.z)));
    if (m_mob.has_animation("Walk")) m_mob.play_animation("Walk");
}
