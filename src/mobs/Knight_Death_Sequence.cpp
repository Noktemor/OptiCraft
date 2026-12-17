#include "mobs/Knight_Death_Sequence.h"
#include "mobs/Boss_Wave_Effect.h"
#include "entities/effects/Environment_Damage.h"
#include "world/blocks/Block_Types.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>

namespace {
struct Shard_Seed {const char* bone; glm::vec3 center; float size;};
// Начинаем с мелкой крошки на плечах и плаще. Большие части появляются
// по реальной позе в момент, когда цельная модель уже почти упала.
constexpr std::array seeds{
    Shard_Seed{"Torso",{-.46f,.23f,.13f},.14f},Shard_Seed{"Torso",{.46f,.23f,.13f},.16f},
    Shard_Seed{"Cloth_Cape_Middle",{.24f,-.14f,0},.17f},Shard_Seed{"Cloth_Cape_Upper",{-.31f,-.15f,0},.13f},
    Shard_Seed{"Head",{.13f,.51f,.09f},.16f},Shard_Seed{"Torso",{0,.05f,.25f},.10f},
    Shard_Seed{"Head",{0,.24f,.02f},.62f},Shard_Seed{"Head",{-.20f,.41f,.05f},.29f},
    Shard_Seed{"Head",{.21f,.42f,.04f},.27f},Shard_Seed{"Torso",{.25f,.18f,.15f},.50f},
    Shard_Seed{"Torso",{-.23f,.13f,.17f},.45f},Shard_Seed{"Spine_Lumbar",{0,.1f,.15f},.56f},
    Shard_Seed{"Pelvis",{0,.09f,0},.50f},Shard_Seed{"Left_Arm",{0,-.13f,0},.43f},
    Shard_Seed{"Right_Arm",{0,-.16f,0},.43f},Shard_Seed{"Left_Forearm",{0,-.20f,0},.37f},
    Shard_Seed{"Right_Forearm",{0,-.20f,0},.35f},Shard_Seed{"Left_Leg",{0,-.23f,0},.47f},
    Shard_Seed{"Right_Leg",{0,-.24f,0},.47f},Shard_Seed{"Left_Leg_Shin",{0,-.29f,0},.39f},
    Shard_Seed{"Right_Leg_Shin",{0,-.31f,0},.36f},Shard_Seed{"Left_Foot",{0,-.04f,.11f},.36f},
    Shard_Seed{"Right_Foot",{0,-.04f,.1f},.34f},Shard_Seed{"Prop_Axe",{-.24f,-1.05f,.2f},.51f},
    Shard_Seed{"Prop_Shield",{0,.05f,.10f},.43f}
};

float grain(std::size_t index,std::uint32_t salt) {
    std::uint32_t bits=static_cast<std::uint32_t>(index+1)*747796405u+salt*2891336453u;
    bits^=bits>>16;
    bits*=2246822519u;
    bits^=bits>>13;
    return static_cast<float>(bits&65535u)/65535.f;
}

bool clear_cube(const Chunk_Manager& chunks,glm::vec3 position,float half) {
    const glm::ivec3 lo=glm::floor(position-glm::vec3(half));
    const glm::ivec3 hi=glm::floor(position+glm::vec3(half));
    for (int x=lo.x;x<=hi.x;++x)
        for (int y=lo.y;y<=hi.y;++y)
            for (int z=lo.z;z<=hi.z;++z) {
                const auto block=Environment_Damage::resident_block(chunks,x,y,z);
                if (!block||get_block_props(*block).is_solid) return false;
            }
    return true;
}
}

bool Knight_Death_Sequence::load(const Mob& knight) {
    static_assert(seeds.size()==seed_count);
    constexpr std::array styles{"Iron","Fur","Ember"};
    for (std::size_t i=0;i<styles.size();++i) {
        Mob piece;
        if (!piece.load("assets/mobs/knight_debris.glb",styles[i])) return false;
        m_assets[i]=piece.model_asset();
    }
    for (std::size_t i=0;i<seeds.size();++i) {
        m_joints[i]=knight.bone_index(seeds[i].bone);
        if (m_joints[i]<0) return false;
    }
    return true;
}

void Knight_Death_Sequence::start(float vertical_velocity) {
    m_vertical_velocity=std::clamp(vertical_velocity,-13.f,0.f);
    m_pose_time=m_air_time=0.f;
    m_landed=m_early=m_replaced=false;
    m_body_visible=true;
    m_shards.clear();
}

bool Knight_Death_Sequence::settle(float dt,const Chunk_Manager& chunks,glm::vec3& feet) {
    if (m_landed) return true;
    m_air_time+=dt;
    m_vertical_velocity=std::max(-18.f,m_vertical_velocity-22.f*dt);
    const auto probe=feet+glm::vec3(0,.12f,0);
    const auto ground=Boss_Wave_Effect::ground_under(chunks,probe,.16f-m_vertical_velocity*dt);
    if (ground) {
        feet.y=*ground;
        m_landed=true;
    } else if (m_air_time>=1.25f) {
        // Чанк мог выгрузиться или под Рыцарем нет пола. Не держим
        // сущность бесконечно; проигрываем финал в последней позиции.
        m_landed=true;
    } else {
        feet.y+=m_vertical_velocity*dt;
    }
    return m_landed;
}

bool Knight_Death_Sequence::release(const Mob& knight,const Chunk_Manager& chunks,int phase,
                                   std::size_t begin,std::size_t end) {
    std::array<glm::mat4,seed_count> frames;
    if (!knight.sample_joint_transforms(m_joints,knight.animation_time(),knight.get_position(),
                                       knight.get_yaw_degrees(),frames)) return false;
    const std::size_t before=m_shards.size();
    try {
        m_shards.reserve(seed_count);
        for (std::size_t i=begin;i<end;++i) {
            const Shard_Seed& seed=seeds[i];
            glm::vec3 pos=glm::vec3(frames[i]*glm::vec4(seed.center,1));
            const bool cinder=i%5==1||i==4;
            Shard piece;
            piece.size=seed.size*(cinder?.73f:1.f);
            const float half=piece.size*.46f;
            // Если край куска начался в блоке, поднимем его только в пределах
            // собственной толщины, не переносим обломок сквозь стену.
            if (!clear_cube(chunks,pos,half)) {
                pos.y+=half*1.65f;
                if (!clear_cube(chunks,pos,half)) continue;
            }
            piece.visual.use_model_asset(m_assets[cinder?2:(phase==3?1:0)]);
            piece.visual.set_position(pos);
            piece.visual.set_scale(piece.size);
            piece.visual.set_roll_pivot_height(0.f);
            piece.yaw=grain(i,3)*360.f;
            piece.roll=grain(i,4)*90.f;
            piece.spin=(grain(i,5)-.5f)*520.f;
            piece.lifetime=std::min(3.11f-m_pose_time,.90f+.62f*grain(i,6));
            const float angle=glm::radians(knight.get_yaw_degrees());
            const glm::vec3 forward{std::sin(angle),0,std::cos(angle)};
            piece.velocity=forward*(.48f+grain(i,7)*1.3f)+
                glm::vec3((grain(i,8)-.5f)*3.6f,.24f+grain(i,9)*1.6f,(grain(i,10)-.5f)*3.6f);
            m_shards.push_back(std::move(piece));
        }
    } catch (...) {
        // Модель не пропадает, если на выделение визуальных обломков не хватило памяти.
        m_shards.resize(before);
        return false;
    }
    return m_shards.size()>before;
}

void Knight_Death_Sequence::advance_shards(float dt,const Chunk_Manager& chunks) {
    for (auto& piece:m_shards) {
        if (piece.age>=piece.lifetime) continue;
        piece.age+=dt;
        piece.velocity.y=std::max(-12.f,piece.velocity.y-13.f*dt);
        glm::vec3 position=piece.visual.get_position();
        const float half=piece.size*.46f;
        for (int axis=0;axis<3;++axis) {
            auto next=position;
            next[axis]+=piece.velocity[axis]*dt;
            if (clear_cube(chunks,next,half)) position=next;
            else {
                piece.velocity[axis]*=-.22f;
                if (axis==1) {
                    piece.velocity.x*=.63f;
                    piece.velocity.z*=.63f;
                    piece.spin*=.64f;
                }
            }
        }
        piece.yaw+=piece.spin*dt;
        piece.roll+=piece.spin*dt*.53f;
        piece.visual.set_position(position);
        piece.visual.set_yaw_degrees(piece.yaw);
        piece.visual.set_roll_degrees(piece.roll);
        const float end=std::clamp((piece.lifetime-piece.age)/.43f,0.f,1.f);
        piece.visual.set_scale(piece.size*end);
    }
}

void Knight_Death_Sequence::advance(float dt,Mob& knight,const Chunk_Manager& chunks,glm::vec3& feet,
                                    float visual_origin_y,int phase) {
    const bool landed=settle(dt,chunks,feet);
    knight.set_position(feet+glm::vec3(0,visual_origin_y,0));
    if (!landed) return;
    advance_shards(dt,chunks);
    m_pose_time+=dt;
    knight.seek_animation(m_pose_time);
    if (!m_early && m_pose_time>=first_break) {
        m_early=true;
        release(knight,chunks,phase,0,early_count);
    }
    if (!m_replaced && m_pose_time>=full_break) {
        m_replaced=true;
        m_body_visible=!release(knight,chunks,phase,early_count,seed_count);
    }
}

void Knight_Death_Sequence::render(const Shader& shader,const glm::mat4& view,
                                   const glm::mat4& projection,float ambient) const {
    for (const auto& piece:m_shards)
        if (piece.age<piece.lifetime) piece.visual.render(shader,view,projection,ambient);
}
