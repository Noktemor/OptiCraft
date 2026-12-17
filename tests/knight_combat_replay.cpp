#include "mobs/Knight_Ai.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "entities/effects/Environment_Damage.h"

#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

// Одинаково запускаем конкретный приём, не подменяя состояние активного
// удара, фазу восстановления, проверки коллизий или запись результата ИИ.
struct Knight_Combat_Replay {
    static void begin(Knight_Ai& knight,Knight_Attack attack,const Knight_Player_View& player) {
        knight.start_attack(attack,player);
    }
    static void jump(Knight_Ai& knight, glm::vec3 target) {
        knight.begin_jump(target, knight.get_phase(), false);
    }
    static void block_attacks(Knight_Ai& knight) { knight.m_attack_cooldown = 300; }
    static void walk(Knight_Ai& knight, glm::vec3 goal, Chunk_Manager& chunks, float speed = 5.2f) {
        knight.move_towards(goal, speed, .05f, chunks);
    }
    static float vertical_velocity(const Knight_Ai& knight) { return knight.m_velocity.y; }
    static bool approaching(const Knight_Ai& knight) { return knight.m_step_approach_time > 0.f; }
    static float yaw(const Knight_Ai& knight) { return knight.m_yaw; }
    static int head(const Knight_Ai& knight) {return knight.m_gaze_joints[1];}
    static float death_time(const Knight_Ai& knight) {return knight.m_death_sequence.pose_time();}
    static bool death_body_visible(const Knight_Ai& knight) {return knight.m_death_sequence.body_visible();}
    static glm::vec3 gaze_target(const Knight_Ai& knight) {return knight.m_gaze_target;}
    static glm::mat4 frame(const Knight_Ai& knight,const char* joint) {
        const auto& model=knight.m_model;
        const int index=model.bone_index(joint);
        glm::mat4 pose;
        assert(model.sample_joint_transforms(std::span{&index,1},model.animation_time(),
            model.get_position(),model.get_yaw_degrees(),std::span{&pose,1}));
        return pose;
    }
};

enum class Scenario {Open,Dodge,Wall,Player_Before_Wall,Rear,Eye_Wall};

static void wall_at(Chunk_Manager& chunks,int z,bool enabled,int base_y=6) {
    for (int x=5;x<=12;++x)
        for (int y=base_y;y<14;++y)
            assert(chunks.set_block_world(x,y,z,enabled?Block_Types::Stone:Block_Types::Air));
}

static void check_renderer_agreement(const Knight_Ai& knight,bool wave) {
    Shader shader;
    glm::mat4 identity(1.f);
    std::vector<glm::vec3> gl,vk;
    {
        Mob::GL_Entity_Sink sink=[&](auto&& draw) {gl.emplace_back(draw.transform[3]);};
        Mob::Scoped_GL_Entity_Sink capture(sink);
        knight.render(shader,identity,identity,1.f);
    }
    {
        Mob::EntitySink sink=[&](auto&& draw) {
            const auto& m=draw.pose.model;
            vk.emplace_back(m[12],m[13],m[14]);
        };
        Mob::ScopedEntitySink capture(sink);
        knight.render(shader,identity,identity,1.f);
    }
    assert(!gl.empty()&&gl.size()==vk.size());
    assert(!wave||gl.size()>1);
    for (std::size_t i=0;i<gl.size();++i) assert(glm::distance(gl[i],vk[i])<.00001f);
}

static void replay(Chunk_Manager& chunks,Knight_Attack move,Scenario scenario) {
    constexpr glm::vec3 origin{8.5f,6.f,8.5f};
    const bool charge=move==Knight_Attack::Charge;
    const bool shielded=scenario==Scenario::Wall;
    const bool ahead=scenario==Scenario::Player_Before_Wall;
    const bool eye_wall=scenario==Scenario::Eye_Wall;
    const int wall_z=charge?13:18;
    Knight_Ai knight("Replay",origin);
    assert(knight.load_model());
    // Дальняя волна доступна в третьей фазе, таран во второй.
    knight.take_damage(charge?430.f:850.f,origin);
    Knight_Player_View player;
    const float target_z=charge?(ahead?12.69f:14.7f):22.5f;
    player.position={origin.x,origin.y,target_z};
    knight.face_towards(player.position);
    Knight_Combat_Replay::begin(knight,move,player);

    int hits=0,damage=0;
    bool activated=false;
    bool finished=false;
    for (int tick=0;tick<120;++tick) {
        const auto result=knight.update(.05f,player,chunks);
        if (!activated && knight.get_state()==Knight_State::Attacking) {
            activated=true;
            // Стену ставим после выхода из подготовки, иначе ИИ правильно
            // не стал бы атаковать цель, которую уже не видит.
            if (shielded||ahead||eye_wall) wall_at(chunks,wall_z,true,eye_wall?8:6);
            if (scenario==Scenario::Rear) {
                // Позади есть реальная коллизия: цель уже внутри габарита
                // тарана или находится прямо на заднем луче волны.
                player.position.z=charge?origin.z-.45f:origin.z-7.f;
            }
        }
        if (result.player_damage) {
            assert(activated&&result.contact_source);
            check_renderer_agreement(knight,!charge);
            ++hits;
            damage+=result.player_damage;
        }
        if (knight.last_completed_attack()==move) {finished=true;break;}
        if (activated&&scenario==Scenario::Dodge) {
            // Для тарана шаг поперёк траектории, для волны прыжок над полом
            // непосредственно перед приходом фронта.
            if (charge) {
                player.position.x+=.75f;
                player.velocity.x=15.f;
            } else {
                const int elapsed=tick-25;
                player.position.y=origin.y+std::clamp(elapsed*.13f,0.f,1.15f);
                player.velocity.y=elapsed>=0&&elapsed<9?2.6f:0.f;
            }
        }
    }
    if (shielded||ahead||eye_wall) wall_at(chunks,wall_z,false,eye_wall?8:6);
    const bool expected=scenario==Scenario::Open||ahead;
    std::cout<<"move="<<static_cast<int>(move)<<" case="<<static_cast<int>(scenario)
             <<" hits="<<hits<<" damage="<<damage<<" recorded="<<knight.last_attack_connected()<<'\n';
    assert(activated&&finished);
    assert(hits==(expected?1:0));
    assert(damage==(expected?(charge?28:32):0));
    assert(knight.last_attack_connected()==expected);
    assert(knight.tactical_observations()==1);
    if (charge) {
        assert(std::abs(knight.get_position().x-origin.x)<.001f);
        if (shielded||ahead) assert(knight.get_position().z+Knight_Ai::BODY_HALF_Z<wall_z+.001f);
    }
}

static int check_gate(Chunk_Manager& chunks,Knight_Attack move,glm::vec3 target,bool concealed) {
    constexpr glm::vec3 origin{8.5f,6.f,8.5f};
    Knight_Ai knight("Vision Replay",origin);
    assert(knight.load_model());
    knight.take_damage(850.f,origin);
    Knight_Player_View player;
    player.position=origin+target;
    knight.face_towards(player.position);
    Knight_Combat_Replay::begin(knight,move,player);
    int hits=0;
    for (int tick=0;tick<150;++tick) {
        const auto out=knight.update(.05f,player,chunks);
        if (out.player_damage) ++hits;
        if (concealed && (knight.get_state()==Knight_State::Attacking||
                          knight.get_state()==Knight_State::Jumping))
            player.visibility_factor=0.f;
        if (knight.last_completed_attack()==move) {
            assert(knight.tactical_observations()==1);
            assert(knight.last_attack_connected()==(hits>0));
            return hits;
        }
    }
    assert(false && "Перезарядка приёма не завершилась");
    return -1;
}

static void check_helmet_tracking(Chunk_Manager& chunks,float damage) {
    constexpr glm::vec3 origin{8.5f,6.f,8.5f};
    Knight_Ai knight("Helmet Replay",origin);
    assert(knight.load_model());
    if (damage>0.f) knight.take_damage(damage,origin);
    Knight_Player_View player;
    player.position=origin+glm::vec3(0,0,12.f);
    knight.face_towards(player.position);
    Knight_Combat_Replay::begin(knight,Knight_Attack::Charge,player);
    for (int tick=0;tick<35 && knight.get_state()!=Knight_State::Attacking;++tick)
        knight.update(.05f,player,chunks);
    assert(knight.get_state()==Knight_State::Attacking);
    const auto before=glm::normalize(glm::vec3(Knight_Combat_Replay::frame(knight,"Head")[2]));
    player.position.x+=3.5f;
    for (int tick=0;tick<7;++tick)
        assert(knight.update(.05f,player,chunks).player_damage==0);
    assert(knight.get_state()==Knight_State::Attacking);
    assert(knight.get_position().z>origin.z+5.f);
    assert(std::abs(knight.get_position().x-origin.x)<.001f);

    const auto frame=Knight_Combat_Replay::frame(knight,"Head");
    const auto after=glm::normalize(glm::vec3(frame[2]));
    const auto toward=glm::normalize(player.position+glm::vec3(0,player.eye_height,0)-glm::vec3(frame[3]));
    std::cout<<"helmet phase="<<knight.get_phase()<<" yaw_component="<<after.x
             <<" pitch_component="<<after.y<<" alignment="<<glm::dot(after,toward)<<std::endl;
    assert(after.x>before.x+.20f && after.y<-.12f);
    assert(glm::dot(after,toward)>.91f);

    Shader shader;
    glm::mat4 identity(1.f),gl_head(1.f),vk_head(1.f);
    float gl_yaw=999.f,vk_yaw=999.f;
    const int head_id=Knight_Combat_Replay::head(knight);
    {
        Mob::GL_Entity_Sink sink=[&](auto&& draw) {
            if (!draw.has_skin) return;
            gl_head=draw.bones[head_id];
            gl_yaw=draw.animation->yaw;
        };
        Mob::Scoped_GL_Entity_Sink capture(sink);
        knight.render(shader,identity,identity,1.f);
    }
    {
        Mob::EntitySink sink=[&](auto&& draw) {
            if (!draw.animation || draw.animation->joints.empty()) return;
            const auto& values=draw.pose.bones[head_id];
            for (int c=0;c<4;++c)
                for (int r=0;r<4;++r) vk_head[c][r]=values[c*4+r];
            vk_yaw=draw.animation->yaw;
        };
        Mob::ScopedEntitySink capture(sink);
        knight.render(shader,identity,identity,1.f);
    }
    assert(std::abs(gl_yaw)<.001f && gl_yaw==vk_yaw);
    for (int c=0;c<4;++c)
        assert(glm::length(gl_head[c]-vk_head[c])<.00001f);

    const auto last_seen=Knight_Combat_Replay::gaze_target(knight);
    player.visibility_factor=0.f;
    player.position.x-=7.f;
    knight.update(.05f,player,chunks);
    assert(glm::distance(last_seen,Knight_Combat_Replay::gaze_target(knight))<.00001f);
}

static void check_death(Chunk_Manager& chunks,float prior_damage,bool airborne) {
    const glm::vec3 ground{8.5f,6.f,8.5f};
    Knight_Ai knight("Death Replay",ground+glm::vec3(0,airborne?3.f:0.f,0));
    assert(knight.load_model());
    if (prior_damage>0.f) knight.take_damage(prior_damage,ground);
    Knight_Player_View player;
    player.position=ground+glm::vec3(0,0,4.f);
    knight.face_towards(player.position);
    unsigned admissions=0;
    bool admit=false;
    auto admission=[&] {++admissions;return admit;};
    assert(!knight.take_damage(5000.f,player.position,Death_Admission::from(admission)));
    assert(!knight.is_dying() && admissions==1);
    admit=true;
    assert(knight.take_damage(5000.f,player.position,Death_Admission::from(admission)));
    assert(!knight.kill());
    assert(!knight.take_damage(5000.f,player.position,Death_Admission::from(admission)));
    assert(admissions==2 && knight.is_dying());

    auto step=[&] {const auto out=knight.update(.05f,player,chunks);assert(out.player_damage==0);};
    auto at=[&](float t) {
        for (int tick=0;tick<100 && Knight_Combat_Replay::death_time(knight)<t;++tick) step();
        assert(Knight_Combat_Replay::death_time(knight)>=t);
    };
    if (airborne) {
        for (int i=0;i<5;++i) step();
        assert(Knight_Combat_Replay::death_time(knight)==0.f);
    }
    at(.74f);
    assert(std::abs(knight.get_position().y-ground.y)<.01f);
    auto point=[&](const char* name) {return glm::vec3(Knight_Combat_Replay::frame(knight,name)[3]);};
    const auto support=point("Left_Foot");
    const auto knee=point("Right_Leg_Shin");
    const auto front_knee=point("Left_Leg_Shin");
    const auto head=point("Head");
    std::cout<<"death phase="<<knight.get_phase()<<" air="<<airborne<<" right_knee="<<(knee.y-ground.y)
             <<" left_knee="<<(front_knee.y-ground.y)<<" foot="<<(support.y-ground.y)<<std::endl;
    assert(knee.y-ground.y<.77f && knee.y-ground.y>.12f);
    assert(front_knee.y-knee.y>.75f);
    assert(support.z-knee.z>.72f);
    assert(support.y-ground.y>.22f && support.y-ground.y<.58f);
    assert(Knight_Combat_Replay::death_body_visible(knight));
    at(1.01f);
    assert(glm::distance(support,point("Left_Foot"))<.028f);
    at(1.47f);
    assert(Knight_Combat_Replay::death_body_visible(knight));
    assert(point("Head").z-head.z>.38f);
    check_renderer_agreement(knight,true); // тело и ранние кусочки в одном кадре
    at(1.76f);
    assert(!Knight_Combat_Replay::death_body_visible(knight));
    check_renderer_agreement(knight,true); // уже только обломки
    at(3.18f);
    assert(knight.is_removable() && admissions==2);
}

static void check_jump_preparation(Chunk_Manager& chunks, float damage) {
    constexpr glm::vec3 ground{8.5f,6.f,8.5f};
    Knight_Ai knight("Jump preparation", ground);
    assert(knight.load_model());
    if (damage > 0.f) knight.take_damage(damage, ground);
    knight.face_towards(ground + glm::vec3(8.f,0.f,0.f));
    Knight_Player_View no_target;
    no_target.alive = false;
    Knight_Combat_Replay::jump(knight, ground + glm::vec3(0.f,0.f,8.f));
    assert(knight.get_state() == Knight_State::Jumping);
    const auto joint_y = [&](const char* name) {
        return Knight_Combat_Replay::frame(knight, name)[3].y;
    };
    const float hip = joint_y("Pelvis");
    const float foot = joint_y("Left_Foot");
    for (int tick = 0; tick < 4; ++tick) {
        assert(knight.update(.05f, no_target, chunks).player_damage == 0);
        assert(glm::distance(knight.get_position(), ground) < .0001f);
    }
    assert(joint_y("Pelvis") < hip - .42f);
    assert(std::abs(joint_y("Left_Foot") - foot) < .17f);
    const auto crouch_forward = glm::normalize(glm::vec3(Knight_Combat_Replay::frame(knight,"Pelvis")[2]));
    assert(crouch_forward.z > .90f && std::abs(crouch_forward.x) < .06f);
    assert(knight.update(.05f, no_target, chunks).player_damage == 0);
    const auto takeoff = knight.get_position() - ground;
    assert(takeoff.y > .55f && takeoff.z > .20f && std::abs(takeoff.x) < .001f);
    const glm::vec3 pelvis_forward = glm::normalize(glm::vec3(Knight_Combat_Replay::frame(knight,"Pelvis")[2]));
    assert(pelvis_forward.z > .90f && std::abs(pelvis_forward.x) < .06f);
    check_renderer_agreement(knight,false);
}

static void check_walking_step_and_drop(Chunk_Manager& chunks) {
    // Две соседние ступени высотой в один блок: вверх пешком, потом
    // обычное падение с края. Проверяем живой ИИ, а не только функцию шага.
    for (int x = 5; x <= 11; ++x)
        for (int z = 11; z <= 16; ++z) {
            assert(chunks.set_block_world(x, 6, z, Block_Types::Stone));
            if (z >= 14) assert(chunks.set_block_world(x, 7, z, Block_Types::Stone));
        }
    Knight_Ai knight("Walk terrain", {8.5f,6.f,8.5f});
    assert(knight.load_model());
    Knight_Combat_Replay::block_attacks(knight);
    const glm::vec3 goal{8.5f,6.f,26.5f};
    Knight_Player_View player;
    player.alive = false;
    knight.face_towards(goal);
    bool first_step = false, second_step = false, accelerating = false;
    float min_fall_velocity = 0.f;
    for (int tick = 0; tick < 95; ++tick) {
        Knight_Combat_Replay::walk(knight, goal, chunks);
        assert(knight.update(.05f, player, chunks).player_damage == 0);
        assert(knight.get_state() != Knight_State::Jumping);
        const auto pos = knight.get_position();
        const float velocity = Knight_Combat_Replay::vertical_velocity(knight);
        if (pos.z < 14.f && std::abs(pos.y - 7.f) < .001f) first_step = true;
        if (std::abs(pos.y - 8.f) < .001f) second_step = true;
        if (second_step && pos.z > 16.f && velocity < 0.f) {
            accelerating |= velocity < min_fall_velocity - .1f && min_fall_velocity < 0.f;
            min_fall_velocity = std::min(min_fall_velocity, velocity);
        }
        if (accelerating && pos.z > 18.f && std::abs(pos.y - 6.f) < .001f) break;
    }
    std::cout<<"terrain stairs="<<first_step<<second_step<<" accelerating="<<accelerating<<" y="<<knight.get_position().y<<" z="<<knight.get_position().z<<std::endl;
    assert(first_step && second_step && accelerating);
    assert(std::abs(knight.get_position().y - 6.f) < .001f);
    for (int x = 5; x <= 11; ++x)
        for (int z = 11; z <= 16; ++z) {
            assert(chunks.set_block_world(x, 6, z, Block_Types::Air));
            if (z >= 14) assert(chunks.set_block_world(x, 7, z, Block_Types::Air));
        }
}

static void check_step_with_navigation(Chunk_Manager& chunks) {
    constexpr glm::vec3 base{8.5f,6.f,10.f};
    for (int x=5; x<=11; ++x)
        for (int z=11; z<=13; ++z)
            assert(chunks.set_block_world(x,6,z,Block_Types::Stone));
    Mob_Nav::System navigation;
    Knight_Player_View player;
    player.position = {8.5f,7.f,14.5f};
    for (bool low_ceiling : {true, false}) {
        if (low_ceiling) for (int x=5; x<=11; ++x)
            for (int z=8; z<=14; ++z)
                assert(chunks.set_block_world(x,13,z,Block_Types::Stone));
        Knight_Ai knight("Step with navigation",base);
        assert(knight.load_model());
        Knight_Combat_Replay::block_attacks(knight);
        knight.face_towards(player.position);
        bool climbed = false;
        for (int tick=0; tick<12; ++tick) {
            navigation.tick(chunks, player.position);
            knight.update(.05f, player, chunks, &navigation);
            assert(knight.get_state() != Knight_State::Jumping);
            climbed |= knight.get_position().y >= 6.99f;
        }
        assert(climbed != low_ceiling);
        if (low_ceiling) for (int x=5; x<=11; ++x)
            for (int z=8; z<=14; ++z)
                assert(chunks.set_block_world(x,13,z,Block_Types::Air));
    }
    for (int x=5; x<=11; ++x)
        for (int z=11; z<=13; ++z)
            assert(chunks.set_block_world(x,6,z,Block_Types::Air));
}

static void check_diagonal_step_commit(Chunk_Manager& chunks) {
    for (int x=9;x<=15;++x) for (int z=11;z<=17;++z)
        assert(chunks.set_block_world(x,6,z,Block_Types::Stone));
    const glm::vec3 start{7.f,6.f,8.5f};
    const glm::vec3 upper{12.f,7.f,16.5f};
    Knight_Ai knight("Diagonal step",start);
    assert(knight.load_model());
    knight.face_towards(upper);
    Knight_Player_View observer;
    observer.alive = false;
    bool started = false;
    for (int tick=0;tick<20;++tick) {
        Knight_Combat_Replay::walk(knight, upper, chunks);
        knight.update(.05f,observer,chunks);
        assert(knight.get_state()!=Knight_State::Jumping);
        if (knight.get_position().y >= 6.99f) {started=true;break;}
    }
    assert(started);
    const auto entry = knight.get_position();
    // Имитируем один запоздавший ответ маршрута, предлагающий уйти назад.
    // Уже начатая ступень не должна от него обрываться и начинаться заново.
    Knight_Combat_Replay::walk(knight, start, chunks);
    knight.update(.05f,observer,chunks);
    assert(knight.get_position().z > entry.z + .05f);
    assert(std::abs(knight.get_position().y - 7.f) < .01f);
    for (int tick=0;tick<16;++tick) {
        Knight_Combat_Replay::walk(knight, upper, chunks);
        knight.update(.05f,observer,chunks);
        assert(knight.get_state()!=Knight_State::Jumping && std::abs(knight.get_position().y-7.f)<.01f);
    }
    assert(knight.get_position().x > 9.f && knight.get_position().z > 12.f);
    std::cout<<"Первый заход на ступень по диагонали прошёл без спуска и смены стороны.\n";
    for (int x=9;x<=15;++x) for (int z=11;z<=17;++z)
        assert(chunks.set_block_world(x,6,z,Block_Types::Air));
}

static void check_step_approach_with_navigation(Chunk_Manager& chunks) {
    for (int x=5;x<=13;++x) for (int z=12;z<=18;++z)
        assert(chunks.set_block_world(x,6,z,Block_Types::Stone));
    Knight_Ai knight("Uneven approach", {8.5f,6.f,9.f});
    assert(knight.load_model());
    Knight_Combat_Replay::block_attacks(knight);
    Mob_Nav::System navigation;
    Knight_Player_View player;
    player.position = {8.5f,7.f,16.f};
    knight.face_towards(player.position);
    int pre_step = 0, entries = 0, stalled = 0;
    float max_turn = 0.f;
    for (int tick=0;tick<38;++tick) {
        // Цель слегка шагает влево и вправо. На последнем блоке пути
        // Рыцарь не должен повторять эти мелкие изменения направления.
        player.position.x = tick%2 ? 9.03f : 7.97f;
        navigation.tick(chunks,player.position);
        const auto before = knight.get_position();
        const float yaw = Knight_Combat_Replay::yaw(knight);
        knight.update(.05f,player,chunks,&navigation);
        const auto after = knight.get_position();
        if (before.y < 6.1f && after.y < 6.1f && Knight_Combat_Replay::approaching(knight)) {
            ++pre_step;
            stalled += after.z - before.z < .10f;
            max_turn = std::max(max_turn,std::abs(std::remainder(Knight_Combat_Replay::yaw(knight)-yaw, glm::radians(360.f))));
        }
        if (after.y > 6.99f && before.y < 6.1f) ++entries;
        if (after.y >= 6.99f && after.z > 13.f) break;
    }
    std::cout<<"Подход с A*: движущихся тактов="<<pre_step-stalled<<" остановок="<<stalled
             <<" подъёмов="<<entries<<" максимальный доворот="<<glm::degrees(max_turn)<<" градуса."<<std::endl;
    assert(pre_step>=3 && stalled==0 && entries==1);
    assert(max_turn<glm::radians(5.f));
    assert(knight.get_position().y>6.99f && knight.get_position().z>13.f);
    for (int x=5;x<=13;++x) for (int z=12;z<=18;++z)
        assert(chunks.set_block_world(x,6,z,Block_Types::Air));
}

static void check_descent_reversal(Chunk_Manager& chunks) {
    for (int x=5;x<=11;++x) for (int z=8;z<=12;++z)
        assert(chunks.set_block_world(x,6,z,Block_Types::Stone));
    const glm::vec3 ledge{8.5f,7.f,12.2f};
    Knight_Ai knight("No bounce from ledge",ledge);
    assert(knight.load_model());
    Knight_Combat_Replay::block_attacks(knight);
    Knight_Player_View player;
    player.position = {8.5f,6.f,22.f};
    knight.face_towards(player.position);
    bool fell = false;
    float last_y = ledge.y;
    for (int tick=0;tick<40;++tick) {
        knight.update(.05f,player,chunks);
        const float y = knight.get_position().y;
        assert(y <= last_y + .001f);
        last_y = y;
        if (y < 6.001f) {fell=true;break;}
    }
    assert(fell);
    // Два быстрых запроса пути назад нагружают саму проверку повторной
    // ступени, без ожидания, пока ИИ довернётся к игроку.
    for (int tick=0;tick<2;++tick) {
        Knight_Combat_Replay::walk(knight, ledge, chunks, 16.f);
        assert(std::abs(knight.get_position().y-6.f)<.001f);
    }
    std::cout<<"После спуска два запроса назад не вызывают подскока на прежний блок.\n";
    for (int x=5;x<=11;++x) for (int z=8;z<=12;++z)
        assert(chunks.set_block_world(x,6,z,Block_Types::Air));
}

static void check_removed_support(Chunk_Manager& chunks, bool in_crouch) {
    // Центральная опора, которую прежние четыре угловых щупа не видели.
    assert(chunks.set_block_world(8, 13, 8, Block_Types::Stone));
    Knight_Ai knight("Removed support", {8.5f,14.f,8.5f});
    assert(knight.load_model());
    Knight_Player_View no_target;
    no_target.alive = false;
    knight.update(.05f, no_target, chunks);
    assert(knight.get_position().y == 14.f);
    if (in_crouch) {
        Knight_Combat_Replay::jump(knight, {8.5f,14.f,17.5f});
        assert(knight.get_state() == Knight_State::Jumping);
        knight.update(.05f, no_target, chunks);
    }
    assert(chunks.set_block_world(8, 13, 8, Block_Types::Air));
    float previous_y = 14.f;
    for (int tick = 0; tick < 100; ++tick) {
        assert(knight.update(.05f, no_target, chunks).player_damage == 0);
        assert(knight.get_position().y < 14.f); // не висит и не отталкивается от воздуха
        assert(knight.get_position().y <= previous_y);
        previous_y = knight.get_position().y;
        if (knight.get_position().y <= 6.f) break;
    }
    assert(knight.get_position().y == 6.f);
    assert(knight.get_position().x == 8.5f && knight.get_position().z == 8.5f);
}

static std::array<float,2> boot_sole_y(const Knight_Ai& knight) {
    Shader shader;
    const glm::mat4 identity(1.f);
    std::array<float,2> lowest{1000.f,1000.f};
    Mob::GL_Entity_Sink sink = [&](auto&& draw) {
        if (!draw.has_skin) return;
        const auto& rig = draw.model->get_bones();
        for (const auto& vertex : draw.model->get_cpu_vertices()) {
            int major = 0;
            for (int i=1; i<4; ++i) if (vertex.joint_weights[i] > vertex.joint_weights[major]) major=i;
            const int bone = vertex.joint_indices[major];
            if (bone<0 || bone>=static_cast<int>(rig.size())) continue;
            const auto& name = rig[bone].name;
            const int leg = name.starts_with("Left_Foot") ? 0 : name.starts_with("Right_Foot") ? 1 : -1;
            if (leg < 0) continue;
            glm::vec4 position(0.f);
            for (int i=0; i<4; ++i) {
                const int joint=vertex.joint_indices[i];
                if (vertex.joint_weights[i]>0.f && joint>=0 && joint<static_cast<int>(draw.bones.size()))
                    position += draw.bones[joint]*glm::vec4(vertex.position,1.f)*vertex.joint_weights[i];
            }
            lowest[leg] = std::min(lowest[leg], (draw.transform * position).y);
        }
    };
    Mob::Scoped_GL_Entity_Sink capture(sink);
    knight.render(shader,identity,identity,1.f);
    return lowest;
}

static void check_offset_feet(Chunk_Manager& chunks, float damage) {
    // Левая подошва на полубоковой ступени, правая на один блок ниже.
    for (int z = 8; z <= 9; ++z) assert(chunks.set_block_world(7,6,z,Block_Types::Stone));
    Knight_Ai knight("Split foothold", {8.25f,7.f,8.5f});
    assert(knight.load_model());
    if (damage > 0.f) knight.take_damage(damage, knight.get_position());
    knight.face_towards(knight.get_position() + glm::vec3(0.f,0.f,4.f));
    Knight_Player_View player;
    player.alive = false;
    for (int tick=0; tick<28; ++tick) knight.update(.05f,player,chunks);
    const auto left = glm::vec3(Knight_Combat_Replay::frame(knight,"Left_Foot")[3]);
    const auto right = glm::vec3(Knight_Combat_Replay::frame(knight,"Right_Foot")[3]);
    const auto soles = boot_sole_y(knight);
    std::cout<<"split stance phase="<<knight.get_phase()<<" ankles="<<left.y<<","<<right.y
             <<" sole="<<soles[0]<<","<<soles[1]<<std::endl;
    assert(left.x < 8.f && right.x > 8.f);
    assert(std::abs((left.y - right.y) - 1.f) < .18f);
    assert(std::abs(soles[0]-7.f)<.055f && std::abs(soles[1]-6.f)<.055f);
    assert(glm::distance(knight.get_position(),glm::vec3(8.25f,7.f,8.5f)) < .01f);
    check_renderer_agreement(knight,false);
    for (int z = 8; z <= 9; ++z) assert(chunks.set_block_world(7,6,z,Block_Types::Air));
}

static void check_edge_balance(Chunk_Manager& chunks) {
    for (int x=5;x<=6;++x) for (int z=9;z<=12;++z)
        assert(chunks.set_block_world(x,8,z,Block_Types::Stone));
    Knight_Ai knight("Body edge is not a foothold",{7.58f,9.f,10.5f});
    assert(knight.load_model());
    knight.face_towards({7.58f,9.f,14.5f});
    Knight_Player_View player;
    player.alive = false;
    for (int tick=0;tick<28;++tick) knight.update(.05f,player,chunks);
    const auto left = glm::vec3(Knight_Combat_Replay::frame(knight,"Left_Foot")[3]);
    const auto right = glm::vec3(Knight_Combat_Replay::frame(knight,"Right_Foot")[3]);
    std::cout<<"ledge recenter x="<<knight.get_position().x<<" feet="<<left.x<<","<<right.x<<std::endl;
    assert(knight.get_position().x < 6.85f);
    assert(left.x < 7.f && right.x < 7.05f);
    assert(std::abs(knight.get_position().y-9.f)<.001f);
    for (int x=5;x<=6;++x) for (int z=9;z<=12;++z)
        assert(chunks.set_block_world(x,8,z,Block_Types::Air));
}

int main() {
    Chunk_Manager chunks(2,false);
    chunks.set_vertical_radius(1);
    chunks.set_world_generator(std::make_shared<World_Generator>("Classic",123,Dimension_Id::Superflat));
    bool ready=false;
    for (int i=0;i<300;++i) {
        chunks.update_player_position(8,6,8);
        chunks.collect_finished_chunks();
        ready=Environment_Damage::resident_block(chunks,8,5,22).has_value()&&
              Environment_Damage::resident_block(chunks,8,13,13).has_value()&&
              Environment_Damage::resident_block(chunks,8,6,8).has_value()&&
              Environment_Damage::resident_block(chunks,8,5,26).has_value();
        if (ready) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(ready);
    for (float damage : {0.f,430.f,850.f}) check_offset_feet(chunks,damage);
    check_edge_balance(chunks);
    check_walking_step_and_drop(chunks);
    check_step_with_navigation(chunks);
    check_diagonal_step_commit(chunks);
    check_step_approach_with_navigation(chunks);
    check_descent_reversal(chunks);
    check_removed_support(chunks, false);
    check_removed_support(chunks, true);
    for (auto move:{Knight_Attack::Charge,Knight_Attack::Shockwave})
        for (auto test:{Scenario::Open,Scenario::Dodge,Scenario::Wall}) replay(chunks,move,test);
    replay(chunks,Knight_Attack::Charge,Scenario::Player_Before_Wall);
    replay(chunks,Knight_Attack::Charge,Scenario::Rear);
    replay(chunks,Knight_Attack::Shockwave,Scenario::Rear);
    replay(chunks,Knight_Attack::Shockwave,Scenario::Eye_Wall);
    using enum Knight_Attack;
    for (const auto [move,distance]:std::array{
        std::pair{Swipe,2.5f},std::pair{Double_Swipe,2.6f},std::pair{Spin_Attack,2.5f},
        std::pair{Rage_Strike,2.8f},std::pair{Ground_Slam,5.f},std::pair{Leap_Strike,10.f},
        std::pair{Charge,6.2f},std::pair{Shockwave,14.f}}) {
        const glm::vec3 position{0,0,distance};
        const int visible=check_gate(chunks,move,position,false);
        const int hidden=check_gate(chunks,move,position,true);
        std::cout<<"visibility move="<<static_cast<int>(move)<<" visible="<<visible
                 <<" concealed="<<hidden<<std::endl;
        assert(visible>0 && hidden==0);
    }
    for (float damage:{0.f,430.f,850.f}) check_jump_preparation(chunks,damage);
    for (float damage:{0.f,430.f,850.f}) check_helmet_tracking(chunks,damage);
    for(float damage:{0.f,430.f,850.f}) check_death(chunks,damage,false);
    check_death(chunks,850.f,true);
    std::cout<<"26 боевых сценариев, 3 подготовки к прыжку, взгляд, 4 смерти, рельеф и стойка на перепаде прошли\n";
}
